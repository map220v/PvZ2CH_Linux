#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libgen.h>

#include <SDL3/SDL.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include "../linker/dlfcn.h"
#include "jvm/jvm.h"
#include "hooks/hooks.hpp"

#define GAME_WIDTH 1600
#define GAME_HEIGHT 900

void enqueue_touch_event(int ident, int x, int y, int prevX, int prevY,
						 double timestamp, int phase);

int main(int argc, char **argv)
{
	int running = 1;

	setenv("SLES_SDL_FREQ", "32000", 1);
	dl_parse_library_path(dirname(argv[0]), ":");
	void *handle = bionic_dlopen("libSrc.so", 0);
	if(!handle) {
		fprintf(stderr, "ERROR: pvz2_loader couldn't load game lib: %s\n", bionic_dlerror());
		exit(1);
	}

	init_pvz2_hooks(handle);

	struct jvm jvm;
	jvm_init(&jvm);
	typeof(jint (void*, void*)) *jni_func = bionic_dlsym(handle, "JNI_OnLoad");
	jni_func(&jvm.vm, NULL);

	union {
		void *ptr;
		jboolean (*fun)(JNIEnv*, jobject, jobject, jobject, jobject);
	} native_game_app_init;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject, jstring);
	} native_app_launch;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject);
	} native_surface_created;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject, jint, jint);
	} native_surface_changed;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject);
	} native_surface_draw_frame;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject);
	} native_become_foreground;

	union {
		void *ptr;
		void (*fun)(JNIEnv*, jobject);
	} native_become_active;

	native_game_app_init.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidGameApp", "Native_GameAppInitialize");
	const jobject game_app_obj = jvm.native.AllocObject(&jvm.env, jvm.native.FindClass(&jvm.env, "com/popcap/SexyAppFramework/AndroidGameApp"));
	const jobject game_surface_obj = jvm.native.AllocObject(&jvm.env, jvm.native.FindClass(&jvm.env, "com/popcap/SexyAppFramework/AndroidSurfaceView"));
	const jobject game_http_obj = jvm.native.AllocObject(&jvm.env, jvm.native.FindClass(&jvm.env, "com/popcap/SexyAppFramework/AndroidHttpProxy"));
	const jobject android_pm_obj = jvm.native.AllocObject(&jvm.env, jvm.native.FindClass(&jvm.env, "android/content/pm/PackageManager"));
	native_game_app_init.fun(&jvm.env, game_app_obj, game_surface_obj, game_http_obj, android_pm_obj);
	set_game_resolution(GAME_WIDTH, GAME_HEIGHT);

	native_app_launch.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidGameApp", "Native_applicationWillFinishLaunching");
	native_app_launch.fun(&jvm.env, game_app_obj, 0);

	if (!SDL_Init(SDL_INIT_VIDEO)) {
		SDL_Log("SDL_Init failed: %s", SDL_GetError());
		return -1;
	}

	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

	SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);


	SDL_Window* window = SDL_CreateWindow(
		"PvZ2", 
		GAME_WIDTH, GAME_HEIGHT, 
		SDL_WINDOW_OPENGL// | SDL_WINDOW_RESIZABLE
	);
	if (!window) {
		SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
		SDL_Quit();
		return -1;
	}

	SDL_GLContext gl_context = SDL_GL_CreateContext(window);
	if (!gl_context) {
		SDL_Log("SDL_GL_CreateContext failed: %s", SDL_GetError());
		SDL_DestroyWindow(window);
		SDL_Quit();
		return -1;
	}

	SDL_GL_SetSwapInterval(1);

	native_surface_created.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidSurfaceView", "Native_onSurfaceCreated");
	native_surface_created.fun(&jvm.env, game_surface_obj);

	native_surface_changed.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidSurfaceView", "Native_onSurfaceChanged");
	native_surface_changed.fun(&jvm.env, game_surface_obj, GAME_WIDTH, GAME_HEIGHT);

	native_become_foreground.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidGameApp", "Native_applicationWillBecomeForeground");
	native_become_foreground.fun(&jvm.env, game_app_obj);
	native_become_active.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidGameApp", "Native_applicationDidBecomeActive");
	native_become_active.fun(&jvm.env, game_app_obj);

	native_surface_draw_frame.ptr = jvm_get_native_method(&jvm, "com.popcap.SexyAppFramework.AndroidSurfaceView", "Native_onDrawFrame");

	int is_mouse_down = 0;
	while (running) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_EVENT_QUIT) {
				running = 0;
			} else if (e.type == SDL_EVENT_WINDOW_RESIZED) {
				native_surface_changed.fun(&jvm.env, game_surface_obj, e.window.data1, e.window.data2);
			} else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
				int x = (int)e.button.x;
				int y = (int)e.button.y;
				double timestamp = (double)SDL_GetTicksNS() / 1000000000.0;
				enqueue_touch_event(1, x, y, x, y, timestamp, 0);
				is_mouse_down = 1;
			} else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
				int x = (int)e.button.x;
				int y = (int)e.button.y;
				double timestamp = (double)SDL_GetTicksNS() / 1000000000.0;
				enqueue_touch_event(1, x, y, x, y, timestamp, 3);
				is_mouse_down = 0;
			} else if (e.type == SDL_EVENT_MOUSE_MOTION) {
				if (is_mouse_down) {
					int x = (int)e.button.x;
					int y = (int)e.button.y;
					double timestamp = (double)SDL_GetTicksNS() / 1000000000.0;
					enqueue_touch_event(1, x, y, x, y, timestamp, 1);
				}
			}
		}
		native_surface_draw_frame.fun(&jvm.env, game_surface_obj);
		SDL_GL_SwapWindow(window);
	}

	SDL_GL_DestroyContext(gl_context);
	SDL_DestroyWindow(window);
	SDL_Quit();

	return 0;
}
