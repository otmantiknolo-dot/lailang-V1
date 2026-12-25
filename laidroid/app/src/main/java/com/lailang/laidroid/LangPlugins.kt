package com.lailang.laidroid

/**
 * Language-plugin registry — the extensible heart of Laidroid.
 *
 * Adding a language = adding ONE [LangPlugin] entry to [LangPlugins.all]
 * (id, name, extensions, highlight keywords, runner type, starter code,
 * examples). The editor, file tree, run button and examples screen all
 * read from this registry, so no other code changes are needed.
 *
 * Runner types:
 *  - NATIVE_LAILANG : run on-device with the real Lailang engine (JNI)
 *  - WEBVIEW_JS     : run JavaScript in a WebView, console captured
 *  - WEBVIEW_HTML   : live HTML/CSS/JS preview in a WebView
 *  - COMING_SOON    : editing + highlighting + examples ready, runner later
 */
enum class RunnerType { NATIVE_LAILANG, WEBVIEW_JS, WEBVIEW_HTML, COMING_SOON }

data class LangPlugin(
    val id: String,
    val name: String,
    val extensions: List<String>,
    val keywords: Set<String>,
    val builtins: Set<String> = emptySet(),
    val lineComment: String = "//",
    val runner: RunnerType,
    val color: Int,               // accent color for gradient chips
    val glyph: String,            // short badge text, e.g. "</>"
    val starter: String,
    val examples: List<Pair<String, String>> = emptyList() // title -> code
)

object LangPlugins {
    val lailang = LangPlugin(
        id = "lailang", name = "Lailang", extensions = listOf("lai"),
        keywords = setOf("ila","if","si","awla","wla","else","sinon","madam","while","tantque",
            "kol","for","pour","fi","in","dans","dalla","def","fonction","rja3","return","retourner",
            "klas","class","classe","jib","import","mn","from","bhal","as","sah","true","vrai",
            "ghalat","false","faux","walo","none","null","w","and","et","aw","or","ou","machi","not",
            "hbas","break","kml","continue","jareb","try","khata","except","catch","doz","pass","armi","raise"),
        builtins = setOf("tba3","print","ecrire","nas","str","texte","raqm","num","tol","len","zid","append",
            "hata","range","qra_milaf","ktb_milaf","http_server","http_get","chaffer","fekk_chifra","sha256",
            "sqlaing_ftah","sqlaing_table","sqlaing_zid","sqlaing_jib","achwa2i","waqt","n3as","pin_mode","masafa"),
        lineComment = "#", runner = RunnerType.NATIVE_LAILANG,
        color = 0xFF00C853.toInt(), glyph = "</>",
        starter = "# Salam! Kteb l-code dyalek hna\ntba3(\"Salam men Lailang!\")\n",
        examples = listOf(
            "الطباعة والمتغيرات" to "tba3(\"Salam! Ana Lailang\")\nism = \"Youssef\"\nomr = 20\nmdina = \"Marrakech\"\ntba3(\"Ismi \" + ism)\ntba3(\"Omri \" + nas(omr))\ntba3(\"Saken f \" + mdina)\n",
            "الشروط" to "noqta = 15\nila noqta >= 10:\n    tba3(\"Najah! Bravo\")\nwla:\n    tba3(\"Hawel marra okhra\")\n",
            "الحلقات" to "kol i fi hata(1, 6):\n    tba3(\"Adad \" + nas(i))\n"
        )
    )

    val javascript = LangPlugin(
        id = "javascript", name = "JavaScript", extensions = listOf("js","mjs"),
        keywords = setOf("const","let","var","function","return","if","else","for","while","class",
            "new","await","async","import","export","from","typeof","switch","case","break","continue","try","catch"),
        builtins = setOf("console","document","window","Math","JSON","Array","Object","Promise","fetch"),
        runner = RunnerType.WEBVIEW_JS, color = 0xFFF7DF1E.toInt(), glyph = "JS",
        starter = "console.log('Salam men JavaScript!');\n",
        examples = listOf(
            "Hello JS" to "const ism = 'Youssef';\nconsole.log('Salam ' + ism);\nfor (let i = 1; i <= 5; i++) console.log(i * i);\n",
            "Arrays" to "const arqam = [10, 20, 30];\nconsole.log(arqam.map(x => x * 2).join(', '));\n"
        )
    )

    val html = LangPlugin(
        id = "html", name = "HTML/CSS", extensions = listOf("html","htm","css"),
        keywords = setOf("html","head","body","div","span","h1","h2","p","a","button","script","style","class","id"),
        runner = RunnerType.WEBVIEW_HTML, color = 0xFFE34F26.toInt(), glyph = "<>",
        starter = "<!DOCTYPE html>\n<html lang=\"ar\" dir=\"rtl\">\n<head><meta charset=\"utf-8\">\n<style>body{font-family:sans-serif;text-align:center;background:#0b1220;color:#fff}h1{color:#00e676}</style>\n</head>\n<body>\n<h1>سلام من لايلانغ</h1>\n<p>أول صفحة ويب ديالي</p>\n<button onclick=\"alert('Bravo!')\">كليكي هنا</button>\n</body></html>\n",
        examples = listOf("صفحة ملونة" to "<!DOCTYPE html><html><head><meta charset='utf-8'><style>body{background:linear-gradient(135deg,#00c853,#00b0ff);color:white;font-family:sans-serif;text-align:center;padding:40px}</style></head><body><h1>Laidroid</h1><p>برمج بلغتك</p></body></html>")
    )

    // ---- Registered now, runners later (architecture-ready) ----
    val python = LangPlugin(
        id = "python", name = "Python", extensions = listOf("py"),
        keywords = setOf("def","return","if","elif","else","for","while","class","import","from","as","try","except","with","lambda","pass","break","continue","True","False","None"),
        builtins = setOf("print","len","range","str","int","list","dict"),
        lineComment = "#", runner = RunnerType.COMING_SOON,
        color = 0xFF3776AB.toInt(), glyph = "Py",
        starter = "print('Salam men Python!')\n",
        examples = listOf("Hello Python" to "ism = 'Youssef'\nprint('Salam', ism)\n")
    )
    val c = LangPlugin(
        id = "c", name = "C / Arduino", extensions = listOf("c","h","ino"),
        keywords = setOf("int","void","char","float","double","return","if","else","for","while","struct","include","define","setup","loop"),
        builtins = setOf("printf","pinMode","digitalWrite","digitalRead","delay","Serial"),
        runner = RunnerType.COMING_SOON, color = 0xFF5C6BC0.toInt(), glyph = "C",
        starter = "#include <stdio.h>\nint main() {\n    printf(\"Salam!\\n\");\n    return 0;\n}\n",
        examples = listOf("Blink Arduino" to "void setup() { pinMode(13, OUTPUT); }\nvoid loop() {\n  digitalWrite(13, HIGH); delay(1000);\n  digitalWrite(13, LOW); delay(1000);\n}\n")
    )
    val cpp = LangPlugin(
        id = "cpp", name = "C++", extensions = listOf("cpp","cc","hpp","cxx"),
        keywords = setOf("int","void","class","public","private","return","if","else","for","while","namespace","template","virtual","const","auto","include","using"),
        builtins = setOf("cout","cin","endl","string","vector","std"),
        runner = RunnerType.COMING_SOON, color = 0xFF00599C.toInt(), glyph = "C++",
        starter = "#include <iostream>\nint main() {\n    std::cout << \"Salam!\" << std::endl;\n}\n"
    )
    val rust = LangPlugin(
        id = "rust", name = "Rust", extensions = listOf("rs"),
        keywords = setOf("fn","let","mut","return","if","else","for","while","struct","impl","enum","match","pub","use","mod","const"),
        builtins = setOf("println","vec","String","Option","Result"),
        runner = RunnerType.COMING_SOON, color = 0xFFDEA584.toInt(), glyph = "Rs",
        starter = "fn main() {\n    println!(\"Salam men Rust!\");\n}\n"
    )
    val csharp = LangPlugin(
        id = "csharp", name = "C#", extensions = listOf("cs"),
        keywords = setOf("using","namespace","class","public","private","static","void","int","string","return","if","else","for","foreach","while","new","var"),
        builtins = setOf("Console","WriteLine","List","Dictionary"),
        runner = RunnerType.COMING_SOON, color = 0xFF9B4F96.toInt(), glyph = "C#",
        starter = "using System;\nclass Program {\n    static void Main() { Console.WriteLine(\"Salam!\"); }\n}\n"
    )

    /** Registry order = display order. Add new languages here. */
    val all: List<LangPlugin> = listOf(lailang, javascript, html, python, c, cpp, rust, csharp)

    fun byExtension(ext: String): LangPlugin =
        all.firstOrNull { ext.lowercase() in it.extensions } ?: lailang

    fun byId(id: String): LangPlugin = all.firstOrNull { it.id == id } ?: lailang

    fun forFileName(name: String): LangPlugin =
        byExtension(name.substringAfterLast('.', ""))
}
