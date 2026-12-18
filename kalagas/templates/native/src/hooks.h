/* What the page asks of the game. Fill these in hooks.c. */
#pragma once
#include <jni.h>
enum TouchPhase { TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP };
void game_start(JNIEnv *env);                                                   /* once, with a GL context ready */
void game_resize(JNIEnv *env, int width, int height);                           /* at the start and when the window changes */
void game_frame(JNIEnv *env, double seconds);                                   /* every frame; seconds since the last one */
void game_touch(JNIEnv *env, enum TouchPhase phase, int finger, float x, float y); /* in canvas pixels */
