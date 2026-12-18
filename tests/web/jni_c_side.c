/* The same table through C syntax. */
#include <jni.h>
int c_side(JNIEnv *env) { return (*env)->GetStringUTFLength(env, (*env)->NewStringUTF(env, "five!")); }
