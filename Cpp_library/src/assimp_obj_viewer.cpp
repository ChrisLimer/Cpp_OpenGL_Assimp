// Single-file OBJ+MTL viewer with Assimp, GLFW, GLAD, GLM, and stb_image
// - Loads an OBJ (with MTL and textures), supports diffuse + normal + specular + opacity maps
// - Simple Blinn-Phong lighting
// - Orbit camera with mouse drag (LMB) and scroll to zoom
// Build (Linux example):
//   g++ Assimp_OBJ_Viewer.cpp -std=c++17 -O2 -Wall -Wextra -lglfw -ldl -lassimp \
//       -I/path/to/glad/include -I/path/to/glm -I/path/to/stb -o obj_viewer \
//       /path/to/glad/src/glad.c
// Run:
//   ./obj_viewer /absolute/or/relative/path/to/model.obj

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <unordered_map>
#include <iostream>
#include <limits>
#include <cstddef>
#include <cmath>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

// --------------------------- Shader helpers ---------------------------
static void checkCompile(GLuint obj, bool program, const char* label){
    GLint success = 0; GLchar log[1024];
    if(!program){ glGetShaderiv(obj, GL_COMPILE_STATUS, &success); }
    else { glGetProgramiv(obj, GL_LINK_STATUS, &success); }
    if(!success){
        if(!program){ glGetShaderInfoLog(obj, 1024, nullptr, log); }
        else { glGetProgramInfoLog(obj, 1024, nullptr, log); }
        std::cerr << "[GL] " << label << " error:\n" << log << std::endl;
        std::exit(EXIT_FAILURE);
    }
}

static GLuint makeShaderProgram(const char* vsSrc, const char* fsSrc){
    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vsSrc, nullptr);
    glCompileShader(vs); checkCompile(vs, false, "Vertex shader");

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fsSrc, nullptr);
    glCompileShader(fs); checkCompile(fs, false, "Fragment shader");

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog); checkCompile(prog, true, "Shader program");

    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

// --------------------------- Vertex/mesh/model ---------------------------
struct Vertex {
    glm::vec3 Position;
    glm::vec3 Normal;
    glm::vec2 TexCoords;
    glm::vec3 Tangent;
};

struct Texture { GLuint id = 0; std::string type; std::string path; bool srgb = false; };

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<unsigned> indices;
    std::vector<Texture> textures;
    GLuint VAO = 0, VBO = 0, EBO = 0;
    // Material (MTL) fallbacks
    glm::vec3 baseColor{0.8f, 0.8f, 0.8f};
    float shininess{64.0f};

    void setup(){
        glGenVertexArrays(1, &VAO);
        glGenBuffers(1, &VBO);
        glGenBuffers(1, &EBO);
        glBindVertexArray(VAO);
        glBindBuffer(GL_ARRAY_BUFFER, VBO);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertices.size()*sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(indices.size()*sizeof(unsigned)), indices.data(), GL_STATIC_DRAW);
        // layout
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Position));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, TexCoords));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Tangent));
        glBindVertexArray(0);
    }

    void draw(GLuint program) const {
        // Bind textures to fixed units and set presence flags
        GLint locHasAlbedo = glGetUniformLocation(program, "uHasAlbedo");
        GLint locHasNormal = glGetUniformLocation(program, "uHasNormal");
        GLint locHasSpec   = glGetUniformLocation(program, "uHasSpecular");
        GLint locHasOpac   = glGetUniformLocation(program, "uHasOpacity");

        bool hasAlbedo=false, hasNormal=false, hasSpec=false, hasOpacity=false;
        // Fixed texture units
        GLint locAlbedo = glGetUniformLocation(program, "uAlbedo");
        GLint locNormal = glGetUniformLocation(program, "uNormal");
        GLint locSpec   = glGetUniformLocation(program, "uSpecular");
        GLint locOpac   = glGetUniformLocation(program, "uOpacity");

        for(const auto& t : textures){
            if(!hasAlbedo && t.type == "texture_diffuse"){ glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id); hasAlbedo = true; }
            else if(!hasNormal && (t.type == "texture_normal")) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, t.id); hasNormal = true; }
            else if(!hasSpec && t.type == "texture_specular") { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, t.id); hasSpec = true; }
            else if(!hasOpacity && t.type == "texture_opacity") { glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, t.id); hasOpacity = true; }
        }
        if(locAlbedo>=0) glUniform1i(locAlbedo, 0);
        if(locNormal>=0) glUniform1i(locNormal, 1);
        if(locSpec>=0)   glUniform1i(locSpec,   2);
        if(locOpac>=0)   glUniform1i(locOpac,   3);

        if(locHasAlbedo>=0) glUniform1i(locHasAlbedo, hasAlbedo);
        if(locHasNormal>=0) glUniform1i(locHasNormal, hasNormal);
        if(locHasSpec>=0)   glUniform1i(locHasSpec,   hasSpec);
        if(locHasOpac>=0)   glUniform1i(locHasOpac,   hasOpacity);

        // Per-mesh material params
        if(GLint loc = glGetUniformLocation(program, "uBaseColor"); loc>=0)
            glUniform3fv(loc, 1, glm::value_ptr(baseColor));
        if(GLint loc2 = glGetUniformLocation(program, "uShininess"); loc2>=0)
            glUniform1f(loc2, shininess);

        glBindVertexArray(VAO);
        glDrawElements(GL_TRIANGLES, (GLsizei)indices.size(), GL_UNSIGNED_INT, 0);
        glBindVertexArray(0);

        // Unbind to be tidy
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
    }
};

static bool isAbsolutePath(const std::string& p){
#ifdef _WIN32
    return p.size()>2 && ((p[1]==':' && (p[2]=='/'||p[2]=='\\')));
#else
    return !p.empty() && p[0]=='/';
#endif
}

static std::string dirOf(const std::string& path){
    size_t pos = path.find_last_of("/\\");
    if(pos==std::string::npos) return "";
    return path.substr(0, pos);
}

static GLuint TextureFromFile(const std::string& path, const std::string& directory, bool gamma){
    std::string filename = path;
    if(!isAbsolutePath(filename)){
        if(!directory.empty()) filename = directory + "/" + path;
    }
    int w,h,n;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(filename.c_str(), &w,&h,&n, 0);
    if(!data){ std::cerr << "Failed to load texture: " << filename << std::endl; return 0; }

    GLenum format = GL_RGB;
    GLenum internalFormat = gamma ? GL_SRGB8 : GL_RGB8;
    if(n==1){ format = GL_RED; internalFormat = GL_R8; }
    else if(n==2){ format = GL_RG; internalFormat = GL_RG8; }
    else if(n==3){ format = GL_RGB; internalFormat = gamma ? GL_SRGB8 : GL_RGB8; }
    else if(n==4){ format = GL_RGBA; internalFormat = gamma ? GL_SRGB8_ALPHA8 : GL_RGBA8; }

    GLuint tex=0; glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    stbi_image_free(data);
    return tex;
}

struct Model {
    std::vector<Mesh> meshes;
    std::string directory;
    std::unordered_map<std::string, GLuint> textureCache; // path -> id

    // aggregate bounds
    glm::vec3 bbMin{ std::numeric_limits<float>::max() };
    glm::vec3 bbMax{ -std::numeric_limits<float>::max() };

    explicit Model(const std::string& path){ load(path); }

    void draw(GLuint program) const { for(const auto& m : meshes) m.draw(program); }

    glm::vec3 center() const { return (bbMin + bbMax) * 0.5f; }
    float radius() const { return glm::length(bbMax - bbMin) * 0.5f; }

private:
    void load(const std::string& path){
        Assimp::Importer importer;
        const aiScene* scene = importer.ReadFile(
            path,
            aiProcess_Triangulate |
            aiProcess_CalcTangentSpace |
            aiProcess_GenSmoothNormals |
            aiProcess_JoinIdenticalVertices |
            aiProcess_FlipUVs
        );
        if(!scene || !scene->mRootNode){
            std::cerr << "ASSIMP: " << importer.GetErrorString() << std::endl;
            std::exit(EXIT_FAILURE);
        }
        directory = dirOf(path);
        processNode(scene->mRootNode, scene);
    }

    void processNode(aiNode* node, const aiScene* scene){
        for(unsigned i=0;i<node->mNumMeshes;++i){
            aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
            meshes.push_back(processMesh(mesh, scene));
        }
        for(unsigned i=0;i<node->mNumChildren;++i){ processNode(node->mChildren[i], scene); }
    }

    Mesh processMesh(aiMesh* mesh, const aiScene* scene){
        Mesh m;
        m.vertices.reserve(mesh->mNumVertices);
        for(unsigned i=0;i<mesh->mNumVertices;++i){
            Vertex v{};
            v.Position = glm::vec3(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
            if(mesh->HasNormals()){
                v.Normal = glm::vec3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
            } else {
                v.Normal = glm::vec3(0,0,1);
            }
            if(mesh->mTextureCoords[0]){
                v.TexCoords = glm::vec2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);
            } else {
                v.TexCoords = glm::vec2(0.0f);
            }
            if(mesh->HasTangentsAndBitangents()){
                v.Tangent = glm::vec3(mesh->mTangents[i].x, mesh->mTangents[i].y, mesh->mTangents[i].z);
            } else {
                v.Tangent = glm::vec3(1,0,0);
            }
            m.vertices.push_back(v);
            // update bounds
            bbMin = glm::min(bbMin, v.Position);
            bbMax = glm::max(bbMax, v.Position);
        }
        for(unsigned i=0;i<mesh->mNumFaces;++i){
            const aiFace& f = mesh->mFaces[i];
            for(unsigned j=0;j<f.mNumIndices;++j) m.indices.push_back(f.mIndices[j]);
        }

        if(mesh->mMaterialIndex >= 0){
            aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
            // Diffuse / BaseColor
            if(!hasType(m.textures, "texture_diffuse"))
                loadMaterialTexture(material, aiTextureType_DIFFUSE, "texture_diffuse", true, m.textures);
            if(!hasType(m.textures, "texture_diffuse"))
                loadMaterialTexture(material, aiTextureType_BASE_COLOR, "texture_diffuse", true, m.textures);
            // Normal: some OBJs use HEIGHT for bump
            loadMaterialTexture(material, aiTextureType_NORMALS, "texture_normal", false, m.textures);
            if(!hasType(m.textures, "texture_normal"))
                loadMaterialTexture(material, aiTextureType_HEIGHT, "texture_normal", false, m.textures);
            // Specular
            loadMaterialTexture(material, aiTextureType_SPECULAR, "texture_specular", false, m.textures);
            // Opacity (map_d)
            loadMaterialTexture(material, aiTextureType_OPACITY, "texture_opacity", false, m.textures);

            // Fallback to MTL Kd and Ns if no textures
            aiColor3D kd(0.8f, 0.8f, 0.8f);
            if(material->Get(AI_MATKEY_COLOR_DIFFUSE, kd) == AI_SUCCESS)
                m.baseColor = glm::vec3(kd.r, kd.g, kd.b);
            float Ns = 64.0f;
            if(material->Get(AI_MATKEY_SHININESS, Ns) == AI_SUCCESS)
                m.shininess = Ns;
        }

        m.setup();
        return m;
    }

    static bool hasType(const std::vector<Texture>& ts, const std::string& type){
        for(const auto& t: ts) if(t.type==type) return true; return false;
    }

    void loadMaterialTexture(aiMaterial* mat, aiTextureType type, const std::string& typeName, bool gamma, std::vector<Texture>& out){
        if(mat->GetTextureCount(type) == 0) return;
        aiString str; if(mat->GetTexture(type, 0, &str) != AI_SUCCESS) return; // first only
        std::string path = str.C_Str();
        GLuint id = 0;
        auto it = textureCache.find(path);
        if(it != textureCache.end()) id = it->second;
        else { id = TextureFromFile(path, directory, gamma); textureCache[path] = id; }
        if(id!=0){ Texture t; t.id=id; t.type=typeName; t.path=path; t.srgb=gamma; out.push_back(t); 
            std::cerr << "[Loaded] " << typeName << ": " << path << "\n"; }
    }
};

// --------------------------- Orbit camera & input ---------------------------
static int gWidth=1280, gHeight=720;
static bool gRotating=false; static bool gPanning=false; static double gLastX=0.0, gLastY=0.0; static double gPanLastX=0.0, gPanLastY=0.0; 
static float gYawDeg = -90.0f, gPitchDeg = -20.0f; // azimuth, elevation
static float gRadius = 3.0f; static glm::vec3 gTarget(0.0f);

static void framebuffer_size_callback(GLFWwindow*, int w, int h){
    gWidth = w; gHeight = h; glViewport(0,0,w,h);
}
static void mouse_button_callback(GLFWwindow* win, int button, int action, int mods){
    (void)mods;
    if(button==GLFW_MOUSE_BUTTON_LEFT){
        if(action==GLFW_PRESS){ gRotating=true; glfwGetCursorPos(win, &gLastX, &gLastY); }
        else if(action==GLFW_RELEASE){ gRotating=false; }
    } else if(button==GLFW_MOUSE_BUTTON_MIDDLE){
        if(action==GLFW_PRESS){ gPanning=true; glfwGetCursorPos(win, &gPanLastX, &gPanLastY); }
        else if(action==GLFW_RELEASE){ gPanning=false; }
        else if(action==GLFW_RELEASE){ gRotating=false; }
    }
}

static void cursor_pos_callback(GLFWwindow* win, double x, double y){
    (void)win;
    if(gRotating){
        double dx = x - gLastX; double dy = y - gLastY; gLastX=x; gLastY=y;
        gYawDeg   += (float)dx * 0.3f;
        gPitchDeg += (float)dy * 0.3f;
        if(gPitchDeg > 89.0f) gPitchDeg = 89.0f; if(gPitchDeg < -89.0f) gPitchDeg = -89.0f;
    }
    if(gPanning){
        double dx = x - gPanLastX; double dy = y - gPanLastY; gPanLastX=x; gPanLastY=y;
        float panSpeed = gRadius * 0.002f; // scale with distance
        float yaw = glm::radians(gYawDeg);
        float pitch = glm::radians(gPitchDeg);
        // vector from target to eye
        glm::vec3 toEye(cosf(pitch)*cosf(yaw), sinf(pitch), cosf(pitch)*sinf(yaw));
        glm::vec3 forward = -glm::normalize(toEye); // eye -> target
        glm::vec3 worldUp(0,1,0);
        glm::vec3 right = glm::normalize(glm::cross(forward, worldUp));
        glm::vec3 up    = glm::normalize(glm::cross(right, forward));
        // Screen-space pan: right = +x, up = -y (invert y since window coords)
        gTarget += (float)(-dx) * panSpeed * right + (float)(dy) * panSpeed * up;
    }
}
static void scroll_callback(GLFWwindow* win, double xoff, double yoff){
    (void)win; (void)xoff; float factor = 1.0f - (float)yoff * 0.1f; if(factor<0.1f) factor=0.1f; gRadius *= factor; if(gRadius<0.1f) gRadius=0.1f;
}

static glm::mat4 computeView(){
    float yaw = glm::radians(gYawDeg); float pitch = glm::radians(gPitchDeg);
    float x = gRadius * cosf(pitch) * cosf(yaw);
    float y = gRadius * sinf(pitch);
    float z = gRadius * cosf(pitch) * sinf(yaw);
    glm::vec3 eye = gTarget + glm::vec3(x,y,z);
    return glm::lookAt(eye, gTarget, glm::vec3(0,1,0));
}

// --------------------------- Shaders ---------------------------
static const char* kVS = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTex;
layout (location = 3) in vec3 aTangent;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProj;

out VS_OUT {
    vec2 uv;
    mat3 TBN;
    vec3 posWorld;
    vec3 normalWorld;
} vs;

void main(){
    mat3 Nmat = mat3(transpose(inverse(uModel)));
    vec3 N = normalize(Nmat * aNormal);
    vec3 T = normalize(Nmat * aTangent);
    T = normalize(T - dot(T, N) * N);
    vec3 B = cross(N, T);

    vs.TBN = mat3(T, B, N);
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vs.posWorld = worldPos.xyz;
    vs.normalWorld = N;
    vs.uv = aTex;
    gl_Position = uProj * uView * worldPos;
}
)GLSL";

static const char* kFS = R"GLSL(
#version 330 core
in VS_OUT {
    vec2 uv;
    mat3 TBN;
    vec3 posWorld;
    vec3 normalWorld;
} fs;

uniform sampler2D uAlbedo;   // sRGB
uniform sampler2D uNormal;   // linear
uniform sampler2D uSpecular; // linear
uniform sampler2D uOpacity;  // linear (grayscale)

uniform bool uHasAlbedo;
uniform bool uHasNormal;
uniform bool uHasSpecular;
uniform bool uHasOpacity;

uniform vec3 uBaseColor;     // from MTL Kd if present

uniform vec3 uLightPos;
uniform vec3 uLightColor;
uniform vec3 uViewPos;
uniform float uShininess; // e.g. 64

out vec4 FragColor;

void main(){
    vec4 albedo = uHasAlbedo ? texture(uAlbedo, fs.uv) : vec4(uBaseColor, 1.0);
    float alpha = albedo.a;
    if(uHasOpacity){ alpha *= texture(uOpacity, fs.uv).r; }
    if(alpha < 0.05) discard; // cutout to avoid halos

    // Normal mapping (fallback to vertex normal)
    vec3 N = normalize(fs.normalWorld);
    if(uHasNormal){
        vec3 nTex = texture(uNormal, fs.uv).xyz * 2.0 - 1.0;
        N = normalize(fs.TBN * nTex);
    }

    vec3 L = normalize(uLightPos - fs.posWorld);
    vec3 V = normalize(uViewPos - fs.posWorld);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = pow(max(dot(N, H), 0.0), uShininess);

    vec3 kd = albedo.rgb; // Already sRGB -> framebuffer sRGB will convert
    vec3 ks = uHasSpecular ? texture(uSpecular, fs.uv).rgb : vec3(0.04);

    float dist = length(uLightPos - fs.posWorld);
    float atten = 1.0 / (1.0 + 0.09*dist + 0.032*dist*dist);

    vec3 color = (kd * diff + ks * spec) * uLightColor * atten;
    FragColor = vec4(color, alpha);
}
)GLSL";

// --------------------------- Main ---------------------------
int main(int argc, char** argv){
    if(argc < 2){
        std::cerr << "Usage: " << argv[0] << " /path/to/model.obj" << std::endl;
        return EXIT_FAILURE;
    }
    std::string modelPath = argv[1];

    if(!glfwInit()){ std::cerr << "GLFW init failed" << std::endl; return EXIT_FAILURE; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* win = glfwCreateWindow(gWidth, gHeight, "OBJ Viewer (Assimp)", nullptr, nullptr);
    if(!win){ std::cerr << "GLFW window creation failed" << std::endl; glfwTerminate(); return EXIT_FAILURE; }
    glfwMakeContextCurrent(win);
    glfwSetFramebufferSizeCallback(win, framebuffer_size_callback);
    glfwSetMouseButtonCallback(win, mouse_button_callback);
    glfwSetCursorPosCallback(win, cursor_pos_callback);
    glfwSetScrollCallback(win, scroll_callback);

    if(!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)){
        std::cerr << "Failed to initialize GLAD" << std::endl; return EXIT_FAILURE; }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if(GLAD_GL_ARB_framebuffer_sRGB || GLAD_GL_VERSION_3_0){ glEnable(GL_FRAMEBUFFER_SRGB); }

    GLuint program = makeShaderProgram(kVS, kFS);

    Model model(modelPath);
    gTarget = model.center();
    gRadius = std::max(model.radius()*2.0f, 1.0f);

    // Light setup
    glm::vec3 lightPos = gTarget + glm::vec3(gRadius*0.7f, gRadius*0.8f, gRadius*0.6f);
    glm::vec3 lightColor(1.0f);

    while(!glfwWindowShouldClose(win)){
        glfwPollEvents();
        // glClearColor(0.08f, 0.09f, 0.10f, 1.0f);
        glClearColor(0.02f, 0.02f, 0.02f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glm::mat4 view = computeView();
        float aspect = (float)gWidth / (float)gHeight;
        glm::mat4 proj = glm::perspective(glm::radians(50.0f), aspect, 0.05f, 1000.0f);
        glm::mat4 modelM = glm::mat4(1.0f);

        glUseProgram(program);
        glUniformMatrix4fv(glGetUniformLocation(program, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(program, "uProj"), 1, GL_FALSE, glm::value_ptr(proj));
        glUniformMatrix4fv(glGetUniformLocation(program, "uModel"), 1, GL_FALSE, glm::value_ptr(modelM));

        // camera position from view matrix
        // Invert view to get camera world position
        glm::mat4 invView = glm::inverse(view);
        glm::vec3 camPos = glm::vec3(invView[3]);

        glUniform3fv(glGetUniformLocation(program, "uLightPos"), 1, glm::value_ptr(lightPos));
        glUniform3fv(glGetUniformLocation(program, "uLightColor"), 1, glm::value_ptr(lightColor));
        glUniform3fv(glGetUniformLocation(program, "uViewPos"), 1, glm::value_ptr(camPos));
        glUniform1f(glGetUniformLocation(program, "uShininess"), 64.0f);

        model.draw(program);

        glfwSwapBuffers(win);
    }

    glfwTerminate();
    return EXIT_SUCCESS;
}
