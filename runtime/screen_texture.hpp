#pragma once

#include <GLES2/gl2.h>
#include <stdint.h>

namespace decks {

// The original 1280 × 480 art, in RGBA8 byte order with the top row first.
class ScreenTexture {
 public:
    enum { Width = 1280, Height = 480 };
    ScreenTexture() : program_(0), texture_(0), quad_(0) {}
    ~ScreenTexture();
    bool init();
    void upload(const uint32_t* rgba);
    void present(int window_width, int window_height);

 private:
    ScreenTexture(const ScreenTexture&);
    ScreenTexture& operator=(const ScreenTexture&);
    GLuint program_, texture_, quad_;
};

} // namespace decks
