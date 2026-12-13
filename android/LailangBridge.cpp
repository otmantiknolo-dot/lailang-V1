#include <jni.h>
#include <atomic>
#include <string>
#include "../src/lailang_api.hpp"

static std::atomic<bool> g_stop_flag{false};
static std::string g_libs_dir;

extern "C" {

JNIEXPORT void JNICALL
Java_com_lailang_ide_LailangEngine_setLibsDir(JNIEnv* env, jobject, jstring dir) {
    const char* c = env->GetStringUTFChars(dir, nullptr);
    g_libs_dir = c ? c : "";
    env->ReleaseStringUTFChars(dir, c);
}

JNIEXPORT void JNICALL
Java_com_lailang_ide_LailangEngine_stop(JNIEnv*, jobject) {
    g_stop_flag.store(true);
}

JNIEXPORT jstring JNICALL
Java_com_lailang_ide_LailangEngine_runCode(JNIEnv* env, jobject, jstring code, jstring workDir) {
    g_stop_flag.store(false);
    const char* c_code = env->GetStringUTFChars(code, nullptr);
    const char* c_dir = env->GetStringUTFChars(workDir, nullptr);

    lailang::EvalOptions opts;
    opts.base_dir = c_dir ? c_dir : ".";
    opts.extra_libs_dir = g_libs_dir;
    opts.stop_flag = &g_stop_flag;

    auto res = lailang::eval_code(c_code ? c_code : "", opts);
    env->ReleaseStringUTFChars(code, c_code);
    env->ReleaseStringUTFChars(workDir, c_dir);

    std::string out = res.output;
    if (!res.ok) {
        out += "\n[Khata" + (res.error_line > 0 ? " f ster " + std::to_string(res.error_line) : "") + "] " + res.error + "\n";
    }
    return env->NewStringUTF(out.c_str());
}

}
