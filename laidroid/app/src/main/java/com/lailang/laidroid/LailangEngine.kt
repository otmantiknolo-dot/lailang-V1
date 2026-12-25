package com.lailang.laidroid

/** Native Lailang engine (JNI -> real C++ engine from ../../src). */
object LailangEngine {
    init { System.loadLibrary("lailang") }
    external fun setLibsDir(dir: String)
    external fun runCode(code: String, workDir: String): String
    external fun transpileArduino(code: String, board: String): String
    external fun version(): String
    external fun stop()
}
