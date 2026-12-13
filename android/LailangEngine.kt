package com.lailang.ide

object LailangEngine {
    init {
        System.loadLibrary("lailang")
        System.loadLibrary("lailang_jni")
    }

    external fun setLibsDir(dir: String)
    external fun runCode(code: String, workDir: String): String
    external fun stop()
}
