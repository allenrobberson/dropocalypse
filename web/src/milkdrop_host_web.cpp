// Dropocalypse for the web - MilkDrop presets through projectM.
//
// The same class as linux/src/milkdrop_host.cpp. A web page can't share textures between two
// WebGL contexts, so projectM draws in ours, and the state it leaves behind is put back after
// each frame. projectM is linked in when the page is built (web/build.sh) rather than loaded.
#include "milkdrop_host.h"

extern "C" {
void* projectm_create();
void projectm_destroy(void*);
void projectm_load_preset_data(void*, const char*, bool);
void projectm_opengl_render_frame_fbo(void*, uint32_t);
void projectm_pcm_add_float(void*, const float*, unsigned int, int);
void projectm_set_window_size(void*, size_t, size_t);
void projectm_set_texture_search_paths(void*, const char**, size_t);
void projectm_set_preset_locked(void*, bool);
void projectm_set_preset_duration(void*, double);
void projectm_set_hard_cut_enabled(void*, bool);
void projectm_set_soft_cut_duration(void*, double);
void projectm_set_fps(void*, int32_t);
}

/// Puts back everything our renderer takes for granted.
static void restoreState() {
    for (int unit = 0; unit < 16; ++unit) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindSampler(unit, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindTexture(GL_TEXTURE_3D, 0);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glBlendEquation(GL_FUNC_ADD);
    glLineWidth(1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

MilkdropHost::~MilkdropHost() {
    if (pm_) projectm_destroy(pm_);
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (tex_) glDeleteTextures(1, &tex_);
}

bool MilkdropHost::init(GLFWwindow*, const std::filesystem::path&, const std::filesystem::path& bundledTextures) {
    if (pm_) return true;
    if (tried_) return false;
    tried_ = true;
    bundledTextures_ = bundledTextures;
    pm_ = projectm_create();
    if (pm_) {
        projectm_set_preset_locked(pm_, true);
        projectm_set_hard_cut_enabled(pm_, false);
        projectm_set_preset_duration(pm_, 1e9);
        projectm_set_soft_cut_duration(pm_, 2.5);
        projectm_set_fps(pm_, 60);
    } else {
        error_ = "The MilkDrop engine couldn't start in this browser.";
    }
    restoreState();
    return pm_ != nullptr;
}

void MilkdropHost::setPreset(const MilkPreset& preset, const std::filesystem::path& userDir, bool smooth) {
    if (!pm_) return;
    std::string data = readMilkFile(preset.path);
    if (data.empty()) return;
    std::vector<std::string> paths = milkTexturePaths(preset.path, userDir, bundledTextures_);
    std::vector<const char*> ptrs;
    for (const auto& p : paths) ptrs.push_back(p.c_str());
    projectm_set_texture_search_paths(pm_, ptrs.data(), ptrs.size());
    projectm_load_preset_data(pm_, data.c_str(), smooth);
    restoreState();
}

void MilkdropHost::ensureSize(int width, int height) {
    if (width == width_ && height == height_ && fbo_) return;
    width_ = width;
    height_ = height;
    if (!tex_) glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!fbo_) glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    projectm_set_window_size(pm_, (size_t)width, (size_t)height);
}

GLuint MilkdropHost::render(int width, int height, const float* samples, int count) {
    if (!pm_ || width < 16 || height < 16) return 0;
    ensureSize(width, height);
    if (samples && count > 0) projectm_pcm_add_float(pm_, samples, (unsigned)count, 1);
    projectm_opengl_render_frame_fbo(pm_, fbo_);
    restoreState();
    return tex_;
}
