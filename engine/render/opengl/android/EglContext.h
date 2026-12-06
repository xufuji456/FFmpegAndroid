#if defined(__ANDROID__)
#ifndef ANDROID_EGL_CONTEXT_H
#define ANDROID_EGL_CONTEXT_H

#include <mutex>

#include <android/native_window.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <EGL/eglplatform.h>
#include <GLES2/gl2.h>

class EglContext {
public:
    EglContext();

    ~EglContext();

    EGLBoolean initContext(EGLContext eglContext = nullptr, EGLNativeWindowType window = nullptr);

    EGLBoolean createEglSurface(EGLNativeWindowType surface);

    EGLBoolean makeCurrent();

    EGLBoolean setSurfaceSize(int width, int height);

    int getSurfaceWidth();

    int getSurfaceHeight();

    EGLBoolean swapBuffers();

    void terminate();

private:

    EGLConfig getEglConfig(int version);

    EGLBoolean setSurfaceWithWindow();

    void onEGLTerminate();

    EGLBoolean isEglValid();

    EGLint mWidth  = 0;
    EGLint mHeight = 0;
    std::mutex mEglMutex;

    EGLConfig mEglConfig   = EGL_NO_CONFIG_KHR;
    EGLDisplay mEglDisplay = EGL_NO_DISPLAY;
    EGLContext mEglContext = EGL_NO_CONTEXT;
    EGLSurface mEglSurface = EGL_NO_SURFACE;

    EGLNativeWindowType mEglWindowType = nullptr;
};

#endif // ANDROID_EGL_CONTEXT_H
#endif // defined(__ANDROID__)
