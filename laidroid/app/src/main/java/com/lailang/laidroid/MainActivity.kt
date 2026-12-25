package com.lailang.laidroid

import android.app.AlertDialog
import android.content.*
import android.content.res.Configuration
import android.graphics.*
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.*
import android.provider.DocumentsContract
import android.text.*
import android.text.style.ForegroundColorSpan
import android.view.*
import android.webkit.*
import android.widget.*
import android.app.Activity
import java.io.File
import java.util.concurrent.Executors

// ---------- i18n: Darija default, العربية, Français, English ----------
object I18n {
    var lang = "darija"
    private val t = mapOf(
        "home" to mapOf("darija" to "الرئيسية","ar" to "الرئيسية","fr" to "Accueil","en" to "Home"),
        "projects" to mapOf("darija" to "المشاريع","ar" to "المشاريع","fr" to "Projets","en" to "Projects"),
        "editor" to mapOf("darija" to "المحرر","ar" to "المحرر","fr" to "Éditeur","en" to "Editor"),
        "examples" to mapOf("darija" to "الأمثلة","ar" to "الأمثلة","fr" to "Exemples","en" to "Examples"),
        "more" to mapOf("darija" to "المزيد","ar" to "المزيد","fr" to "Plus","en" to "More"),
        "run" to mapOf("darija" to "شغّل","ar" to "تشغيل","fr" to "Exécuter","en" to "Run"),
        "terminal" to mapOf("darija" to "التيرمينال","ar" to "الطرفية","fr" to "Terminal","en" to "Terminal"),
        "lessons" to mapOf("darija" to "الدروس","ar" to "الدروس","fr" to "Leçons","en" to "Lessons"),
        "libraries" to mapOf("darija" to "المكتبات","ar" to "المكتبات","fr" to "Bibliothèques","en" to "Libraries"),
        "settings" to mapOf("darija" to "الإعدادات","ar" to "الإعدادات","fr" to "Réglages","en" to "Settings"),
        "new_project" to mapOf("darija" to "مشروع جديد","ar" to "مشروع جديد","fr" to "Nouveau projet","en" to "New project"),
        "open_folder" to mapOf("darija" to "فتح مجلد مشروع","ar" to "فتح مجلد مشروع","fr" to "Ouvrir un dossier","en" to "Open project folder"),
        "recent" to mapOf("darija" to "آخر المشاريع","ar" to "المشاريع الأخيرة","fr" to "Projets récents","en" to "Recent projects"),
        "output" to mapOf("darija" to "النتيجة","ar" to "النتيجة","fr" to "Résultat","en" to "Output"),
        "coming" to mapOf("darija" to "التشغيل جاي قريباً، التحرير والتلوين خدامين دابا","ar" to "التشغيل قادم قريباً","fr" to "Exécution bientôt","en" to "Runner coming soon; editing works now"),
        "slogan" to mapOf("darija" to "برمج بلغتك","ar" to "برمج بلغتك","fr" to "Code dans ta langue","en" to "Code in your language")
    )
    fun s(key: String): String = t[key]?.get(lang) ?: t[key]?.get("en") ?: key
}

data class Doc(
    var title: String,
    var text: String,
    var langId: String,
    var uri: String? = null,      // SAF document uri
    var path: String? = null      // app-storage file path
)

class MainActivity : Activity() {
    private lateinit var content: FrameLayout
    private lateinit var navBar: LinearLayout
    private val prefs by lazy { getSharedPreferences("laidroid", MODE_PRIVATE) }
    private val io = Executors.newCachedThreadPool()
    private val docs = mutableListOf<Doc>()
    private var activeDoc = -1
    private var editor: EditText? = null
    private var gutter: TextView? = null
    private var outputView: TextView? = null
    private var preview: WebView? = null
    private var projectRoot: DocFile? = null
    private var projectStack = mutableListOf<DocFile>()
    private var appProjectDir: File? = null
    private val handler = Handler(Looper.getMainLooper())
    private var highlightRunnable: Runnable? = null
    private var saveRunnable: Runnable? = null
    private var applyingHighlight = false

    // theme (follows phone by default)
    private val dark: Boolean get() = when (prefs.getString("theme", "system")) {
        "dark" -> true; "light" -> false
        else -> (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES
    }
    private val bg get() = if (dark) 0xFF0B1220.toInt() else 0xFFF6F8FB.toInt()
    private val card get() = if (dark) 0x59FFFFFF else 0x66FFFFFF  // frosted glass
    private val glassBorder get() = if (dark) 0x40FFFFFF else 0x80FFFFFF.toInt()
    private val fg get() = if (dark) 0xFFF2F7FF.toInt() else 0xFF12233A.toInt()
    private val muted get() = if (dark) 0xFF9FB3C8.toInt() else 0xFF5B7186.toInt()
    private val green = 0xFF00C853.toInt()
    private val cyan = 0xFF00B0FF.toInt()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        I18n.lang = prefs.getString("ui_lang", "darija") ?: "darija"
        installLibs()
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            // colorful gradient backdrop so the glass blur/translucency is visible
            background = GradientDrawable(GradientDrawable.Orientation.TL_BR,
                if (dark) intArrayOf(0xFF071224.toInt(), 0xFF0B2A4A.toInt(), 0xFF123B2A.toInt(), 0xFF2A1245.toInt())
                else intArrayOf(0xFFE3F2FD.toInt(), 0xFFE8F5E9.toInt(), 0xFFFCE4EC.toInt(), 0xFFEDE7F6.toInt()))
        }
        content = FrameLayout(this)
        root.addView(content, LinearLayout.LayoutParams(-1, 0, 1f))
        navBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; background = glassDrawable(0f); elevation = 18f
            setPadding(dp(6), dp(6), dp(6), dp(8))
        }
        root.addView(navBar, LinearLayout.LayoutParams(-1, -2))
        setContentView(root)
        buildNav(0)
        showHome()
        if (docs.isEmpty()) openDoc(Doc("main.lai", LangPlugins.lailang.starter, "lailang"), switchToEditor = false)
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun installLibs() {
        io.execute {
            try {
                val dir = File(filesDir, "libs"); dir.mkdirs()
                assets.list("libs")?.forEach { name ->
                    val f = File(dir, name)
                    if (!f.exists()) assets.open("libs/$name").use { i -> f.outputStream().use { i.copyTo(it) } }
                }
                LailangEngine.setLibsDir(dir.absolutePath)
            } catch (e: Exception) { }
        }
    }

    // ---------- UI helpers: gradient rounded cards/icons (Instagram-like) ----------
    private fun gradient(c1: Int, c2: Int, radius: Float = 24f): GradientDrawable =
        GradientDrawable(GradientDrawable.Orientation.TL_BR, intArrayOf(c1, c2)).apply { cornerRadius = radius }

    private fun rounded(color: Int, radius: Float = 24f): GradientDrawable =
        GradientDrawable().apply { setColor(color); cornerRadius = radius }

    /** Frosted glass: translucent fill + subtle light border + soft shadow.
        On API 31+ a RenderEffect blur is applied to glass surfaces. */
    private fun glassDrawable(radius: Float = 28f): GradientDrawable =
        GradientDrawable(GradientDrawable.Orientation.TL_BR,
            intArrayOf(card, if (dark) 0x33FFFFFF else 0x40FFFFFF)).apply {
            cornerRadius = radius
            setStroke(dp(1), glassBorder)
        }

    private fun applyGlassBlur(view: View) {
        if (Build.VERSION.SDK_INT >= 31) {
            try { view.setRenderEffect(android.graphics.RenderEffect.createBlurEffect(18f, 18f, android.graphics.Shader.TileMode.CLAMP)) }
            catch (e: Exception) { }
        }
    }

    private fun label(text: String, size: Float = 16f, color: Int = fg, bold: Boolean = false): TextView =
        TextView(this).apply {
            this.text = text; textSize = size; setTextColor(color)
            if (bold) typeface = Typeface.DEFAULT_BOLD
        }

    private fun chip(glyph: String, color: Int, size: Int = 52): TextView = TextView(this).apply {
        text = glyph; gravity = Gravity.CENTER; setTextColor(Color.WHITE)
        typeface = Typeface.DEFAULT_BOLD; textSize = if (glyph.length > 2) 13f else 17f
        background = gradient(color, shiftColor(color))
        layoutParams = LinearLayout.LayoutParams(dp(size), dp(size))
    }

    private fun shiftColor(c: Int): Int {
        val hsv = FloatArray(3); Color.colorToHSV(c, hsv); hsv[0] = (hsv[0] + 55f) % 360f
        return Color.HSVToColor(hsv)
    }

    private fun cardRow(glyph: String, color: Int, title: String, sub: String, onClick: () -> Unit = {}): View {
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
            background = glassDrawable(); elevation = 10f
            setPadding(dp(14), dp(12), dp(14), dp(12))
            layoutParams = LinearLayout.LayoutParams(-1, -2).apply { setMargins(dp(14), dp(6), dp(14), dp(6)) }
            setOnClickListener { onClick() }
        }
        row.addView(chip(glyph, color))
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(14), 0, 0, 0) }
        col.addView(label(title, 17f, fg, true))
        if (sub.isNotEmpty()) col.addView(label(sub, 13f, muted))
        row.addView(col, LinearLayout.LayoutParams(0, -2, 1f))
        row.addView(label("‹", 24f, muted))
        return row
    }

    private fun screen(title: String): LinearLayout {
        content.removeAllViews()
        val scroll = ScrollView(this)
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(0, dp(10), 0, dp(20)) }
        col.addView(label(title, 26f, fg, true).apply { setPadding(dp(18), dp(8), dp(18), dp(6)) })
        scroll.addView(col); content.addView(scroll)
        return col
    }

    private fun buildNav(selected: Int) {
        navBar.removeAllViews()
        val items = listOf(
            Triple("⌂", "home", 0xFF00C853.toInt()),
            Triple("▦", "projects", 0xFF7C4DFF.toInt()),
            Triple("</>", "editor", 0xFF00B0FF.toInt()),
            Triple("★", "examples", 0xFFFF9100.toInt()),
            Triple("☰", "more", 0xFFE040FB.toInt())
        )
        items.forEachIndexed { i, (glyph, key, color) ->
            val item = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER
                setPadding(0, dp(4), 0, dp(2))
                if (i == selected) background = gradient(color, shiftColor(color), 36f)
                setOnClickListener {
                    buildNav(i)
                    when (i) { 0 -> showHome(); 1 -> showProjects(); 2 -> showEditor(); 3 -> showExamples(); else -> showMore() }
                }
            }
            item.addView(label(glyph, 19f, if (i == selected) Color.WHITE else muted, true).apply { gravity = Gravity.CENTER })
            item.addView(label(I18n.s(key), 11f, if (i == selected) Color.WHITE else muted).apply { gravity = Gravity.CENTER })
            navBar.addView(item, LinearLayout.LayoutParams(0, -2, 1f))
        }
    }

    // ---------- Home ----------
    private fun showHome() {
        val col = screen("Laidroid")
        col.addView(label(I18n.s("slogan") + "  •  Lailang 8.0", 15f, green, true)
            .apply { setPadding(dp(18), 0, dp(18), dp(10)) })
        col.addView(cardRow("+", green, I18n.s("new_project"), "Lailang • JS • HTML/CSS") { newProjectDialog() })
        col.addView(cardRow("▦", 0xFF7C4DFF.toInt(), I18n.s("open_folder"), "VS Code style") { pickFolder() })
        col.addView(cardRow("▶", cyan, I18n.s("editor"), docs.getOrNull(activeDoc)?.title ?: "main.lai") { buildNav(2); showEditor() })
        col.addView(cardRow(">_", 0xFF263238.toInt(), I18n.s("terminal"), "Linux shell + lailang") { showTerminal() })
        col.addView(cardRow("✎", 0xFFFF9100.toInt(), I18n.s("lessons"), "tba3 • المتغيرات • الشروط") { showLessons() })
        col.addView(cardRow("⛨", 0xFFE040FB.toInt(), I18n.s("libraries"), "chabaka • toghrat • antivirus") { showLibraries() })
        val recents = prefs.getString("recent_projects", "")?.split("\n")?.filter { it.isNotBlank() } ?: emptyList()
        if (recents.isNotEmpty()) {
            col.addView(label(I18n.s("recent"), 18f, fg, true).apply { setPadding(dp(18), dp(14), dp(18), dp(4)) })
            recents.take(5).forEach { entry ->
                val parts = entry.split("|", limit = 2)
                col.addView(cardRow("▦", 0xFF546E7A.toInt(), parts.getOrNull(1) ?: entry, "") {
                    if (parts[0].startsWith("content://")) openSafRoot(Uri.parse(parts[0]))
                    else { appProjectDir = File(parts[0]); projectRoot = null; buildNav(1); showProjects() }
                })
            }
        }
        col.addView(label("🌐 otmantiknolo-dot.github.io/lailang-V1", 13f, cyan)
            .apply { setPadding(dp(18), dp(16), dp(18), 0)
                setOnClickListener { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://otmantiknolo-dot.github.io/lailang-V1/"))) } })
    }

    private fun rememberRecent(key: String, name: String) {
        val old = prefs.getString("recent_projects", "")?.split("\n")?.filter { it.isNotBlank() && !it.startsWith("$key|") } ?: emptyList()
        prefs.edit().putString("recent_projects", (listOf("$key|$name") + old).take(8).joinToString("\n")).apply()
    }

    private fun newProjectDialog() {
        val input = EditText(this).apply { hint = "ism l-machrou3"; setText("machrou3i") }
        val langs = LangPlugins.all.filter { it.runner != RunnerType.COMING_SOON }
        var chosen = langs[0]
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(20), dp(10), dp(20), 0) }
        box.addView(input)
        val spinner = Spinner(this)
        spinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, langs.map { it.name })
        spinner.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(p: AdapterView<*>?, v: View?, pos: Int, id: Long) { chosen = langs[pos] }
            override fun onNothingSelected(p: AdapterView<*>?) {}
        }
        box.addView(spinner)
        AlertDialog.Builder(this).setTitle(I18n.s("new_project")).setView(box)
            .setPositiveButton("OK") { _, _ ->
                val name = input.text.toString().ifBlank { "machrou3i" }.replace(Regex("[^\\w\\- ]"), "_")
                val dir = File(File(filesDir, "projects"), name); dir.mkdirs()
                val ext = chosen.extensions[0]
                val main = File(dir, "main.$ext"); if (!main.exists()) main.writeText(chosen.starter)
                appProjectDir = dir; projectRoot = null
                rememberRecent(dir.absolutePath, name)
                openDoc(Doc(main.name, main.readText(), chosen.id, path = main.absolutePath))
            }.setNegativeButton("✕", null).show()
    }

    // ---------- Projects / file explorer (VS Code style) ----------
    private fun pickFolder() {
        startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQ_TREE)
    }
    private fun pickImportFile() {
        startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE); type = "*/*"
        }, REQ_IMPORT)
    }

    private fun openSafRoot(uri: Uri) {
        try {
            contentResolver.takePersistableUriPermission(uri,
                Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
        } catch (e: Exception) { }
        projectRoot = DocFile.tree(this, uri)
        projectStack = mutableListOf(projectRoot!!)
        appProjectDir = null
        rememberRecent(uri.toString(), projectRoot?.name ?: "project")
        buildNav(1); showProjects()
    }

    private fun showProjects() {
        val col = screen(I18n.s("projects"))
        val actions = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(14), 0, dp(14), dp(6)) }
        fun actBtn(text: String, color: Int, fn: () -> Unit) = Button(this).apply {
            this.text = text; setTextColor(Color.WHITE); background = gradient(color, shiftColor(color), 40f)
            setOnClickListener { fn() }
            layoutParams = LinearLayout.LayoutParams(0, -2, 1f).apply { setMargins(dp(4), 0, dp(4), 0) }
        }
        actions.addView(actBtn(I18n.s("open_folder"), 0xFF7C4DFF.toInt()) { pickFolder() })
        actions.addView(actBtn(I18n.s("new_project"), green) { newProjectDialog() })
        actions.addView(actBtn("Import", cyan) { pickImportFile() })
        col.addView(actions)

        val root = projectRoot
        if (root != null) {
            val cur = projectStack.lastOrNull() ?: root
            col.addView(label("📁 " + projectStack.joinToString(" / ") { it.name ?: "" }, 14f, muted)
                .apply { setPadding(dp(18), dp(6), dp(18), dp(6)) })
            val tools = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(14), 0, dp(14), 0) }
            if (projectStack.size > 1) tools.addView(actBtn("⬆ ..", 0xFF546E7A.toInt()) { projectStack.removeAt(projectStack.lastIndex); showProjects() })
            tools.addView(actBtn("+ File", green) { createInSaf(cur, false) })
            tools.addView(actBtn("+ Folder", 0xFFFF9100.toInt()) { createInSaf(cur, true) })
            tools.addView(actBtn("🔎", cyan) { searchProjectDialog() })
            col.addView(tools)
            val children = try { cur.listFiles().toList() } catch (e: Exception) { emptyList() }
            children.sortedWith(compareByDescending<DocFile> { it.isDirectory }.thenBy { it.name?.lowercase() })
                .forEach { child -> col.addView(fileRowSaf(child)) }
            if (children.isEmpty()) col.addView(label("—", 14f, muted).apply { setPadding(dp(18), dp(10), 0, 0) })
        } else if (appProjectDir != null) {
            val dir = appProjectDir!!
            col.addView(label("📁 " + dir.name, 14f, muted).apply { setPadding(dp(18), dp(6), dp(18), dp(6)) })
            val tools = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(14), 0, dp(14), 0) }
            tools.addView(actBtn("+ File", green) { createInAppDir(dir) })
            tools.addView(actBtn("🔎", cyan) { searchProjectDialog() })
            col.addView(tools)
            dir.walkTopDown().maxDepth(4).filter { it != dir }
                .sortedWith(compareByDescending<File> { it.isDirectory }.thenBy { it.name.lowercase() })
                .forEach { f -> col.addView(fileRowApp(f, dir)) }
        } else {
            // app projects list
            val base = File(filesDir, "projects"); base.mkdirs()
            base.listFiles()?.filter { it.isDirectory }?.forEach { dir ->
                col.addView(cardRow("▦", 0xFF7C4DFF.toInt(), dir.name, dir.absolutePath) {
                    appProjectDir = dir; rememberRecent(dir.absolutePath, dir.name); showProjects()
                })
            }
            col.addView(label(I18n.s("open_folder") + " — VS Code style", 14f, muted)
                .apply { setPadding(dp(18), dp(12), dp(18), 0) })
        }
    }

    private fun fileGlyph(name: String, isDir: Boolean): Pair<String, Int> {
        if (isDir) return "📁" to 0xFFFFB300.toInt()
        val p = LangPlugins.forFileName(name)
        return p.glyph to p.color
    }

    private fun fileRowSaf(child: DocFile): View {
        val name = child.name ?: "?"
        val (glyph, color) = fileGlyph(name, child.isDirectory)
        val row = cardRow(glyph, color, name, if (child.isDirectory) "" else LangPlugins.forFileName(name).name) {
            if (child.isDirectory) { projectStack.add(child); showProjects() }
            else openSafFile(child)
        }
        row.setOnLongClickListener { fileMenuSaf(child); true }
        return row
    }

    private fun fileRowApp(f: File, base: File): View {
        val rel = f.relativeTo(base).path
        val (glyph, color) = fileGlyph(f.name, f.isDirectory)
        val row = cardRow(glyph, color, rel, if (f.isDirectory) "" else LangPlugins.forFileName(f.name).name) {
            if (!f.isDirectory) openDoc(Doc(f.name, f.readText(), LangPlugins.forFileName(f.name).id, path = f.absolutePath))
        }
        row.setOnLongClickListener { fileMenuApp(f); true }
        return row
    }

    private fun openSafFile(child: DocFile) {
        io.execute {
            val text = try {
                contentResolver.openInputStream(child.uri)?.bufferedReader()?.readText() ?: ""
            } catch (e: Exception) { "" }
            runOnUiThread {
                openDoc(Doc(child.name ?: "file", text, LangPlugins.forFileName(child.name ?: "").id, uri = child.uri.toString()))
            }
        }
    }

    private fun nameDialog(title: String, initial: String, ok: (String) -> Unit) {
        val input = EditText(this).apply { setText(initial); setSelection(initial.length) }
        AlertDialog.Builder(this).setTitle(title).setView(input)
            .setPositiveButton("OK") { _, _ -> ok(input.text.toString().trim()) }
            .setNegativeButton("✕", null).show()
    }

    private fun createInSaf(parent: DocFile, folder: Boolean) {
        nameDialog(if (folder) "+ Folder" else "+ File", if (folder) "folder" else "main.lai") { name ->
            if (name.isBlank()) return@nameDialog
            io.execute {
                try {
                    if (folder) parent.createDirectory(name)
                    else parent.createFile("text/plain", name)?.let { doc ->
                        val lang = LangPlugins.forFileName(name)
                        contentResolver.openOutputStream(doc.uri)?.use { it.write(lang.starter.toByteArray()) }
                    }
                } catch (e: Exception) { }
                runOnUiThread { showProjects() }
            }
        }
    }

    private fun createInAppDir(dir: File) {
        nameDialog("+ File", "main.lai") { name ->
            if (name.isBlank()) return@nameDialog
            val f = File(dir, name); f.parentFile?.mkdirs()
            if (!f.exists()) f.writeText(LangPlugins.forFileName(name).starter)
            showProjects()
        }
    }

    private fun fileMenuSaf(child: DocFile) {
        val name = child.name ?: "?"
        AlertDialog.Builder(this).setTitle(name)
            .setItems(arrayOf("✎ Rename", "🗑 Delete", "↗ Share")) { _, which ->
                when (which) {
                    0 -> nameDialog("Rename", name) { n -> io.execute { try { child.renameTo(n) } catch (e: Exception) {}; runOnUiThread { showProjects() } } }
                    1 -> io.execute { try { child.delete() } catch (e: Exception) {}; runOnUiThread { showProjects() } }
                    2 -> shareText(name, try { contentResolver.openInputStream(child.uri)?.bufferedReader()?.readText() ?: "" } catch (e: Exception) { "" })
                }
            }.show()
    }

    private fun fileMenuApp(f: File) {
        AlertDialog.Builder(this).setTitle(f.name)
            .setItems(arrayOf("✎ Rename", "🗑 Delete", "↗ Share")) { _, which ->
                when (which) {
                    0 -> nameDialog("Rename", f.name) { n -> f.renameTo(File(f.parentFile, n)); showProjects() }
                    1 -> { f.deleteRecursively(); showProjects() }
                    2 -> shareText(f.name, if (f.isFile) f.readText() else "")
                }
            }.show()
    }

    private fun shareText(title: String, text: String) {
        startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"; putExtra(Intent.EXTRA_SUBJECT, title); putExtra(Intent.EXTRA_TEXT, text)
        }, title))
    }

    private fun searchProjectDialog() {
        nameDialog("🔎 Search in project", "") { q ->
            if (q.isBlank()) return@nameDialog
            io.execute {
                val hits = mutableListOf<Pair<String, () -> Unit>>()
                fun scanText(name: String, read: () -> String, open: () -> Unit) {
                    try { if (read().contains(q, ignoreCase = true)) hits.add(name to open) } catch (e: Exception) { }
                }
                projectRoot?.let { root ->
                    fun walk(d: DocFile, depth: Int) {
                        if (depth > 6 || hits.size > 60) return
                        d.listFiles().forEach { c ->
                            if (c.isDirectory) walk(c, depth + 1)
                            else scanText(c.name ?: "?",
                                { contentResolver.openInputStream(c.uri)?.bufferedReader()?.readText() ?: "" },
                                { openSafFile(c) })
                        }
                    }
                    walk(root, 0)
                }
                appProjectDir?.walkTopDown()?.maxDepth(6)?.filter { it.isFile }?.forEach { f ->
                    scanText(f.name, { f.readText() },
                        { openDoc(Doc(f.name, f.readText(), LangPlugins.forFileName(f.name).id, path = f.absolutePath)) })
                }
                runOnUiThread {
                    if (hits.isEmpty()) toast("Walo / لا نتائج")
                    else AlertDialog.Builder(this).setTitle("🔎 \"$q\" (${hits.size})")
                        .setItems(hits.map { it.first }.toTypedArray()) { _, i -> hits[i].second() }.show()
                }
            }
        }
    }

    private fun toast(msg: String) = Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK || data?.data == null) return
        val uri = data.data!!
        when (requestCode) {
            REQ_TREE -> openSafRoot(uri)
            REQ_IMPORT -> io.execute {
                val doc = DocFile.single(this, uri)
                val name = doc?.name ?: "imported.lai"
                val text = try { contentResolver.openInputStream(uri)?.bufferedReader()?.readText() ?: "" } catch (e: Exception) { "" }
                val dir = appProjectDir ?: File(filesDir, "projects/imported").apply { mkdirs() }
                val f = File(dir, name); f.writeText(text)
                runOnUiThread { openDoc(Doc(name, text, LangPlugins.forFileName(name).id, path = f.absolutePath)) }
            }
        }
    }

    // ---------- Editor ----------
    private fun openDoc(doc: Doc, switchToEditor: Boolean = true) {
        val existing = docs.indexOfFirst { (it.uri != null && it.uri == doc.uri) || (it.path != null && it.path == doc.path) }
        if (existing >= 0) activeDoc = existing
        else { docs.add(doc); activeDoc = docs.lastIndex }
        if (switchToEditor) { buildNav(2); showEditor() }
    }

    private fun currentDoc(): Doc? = docs.getOrNull(activeDoc)

    private fun showEditor() {
        content.removeAllViews()
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(bg) }
        // tabs
        val tabsScroll = HorizontalScrollView(this)
        val tabs = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(8), dp(8), dp(8), dp(4)) }
        docs.forEachIndexed { i, d ->
            val lang = LangPlugins.byId(d.langId)
            val tab = TextView(this).apply {
                text = "${lang.glyph}  ${d.title}  ✕"
                setTextColor(if (i == activeDoc) Color.WHITE else fg); textSize = 13f
                typeface = Typeface.DEFAULT_BOLD
                background = if (i == activeDoc) gradient(lang.color, shiftColor(lang.color), 36f) else rounded(card, 36f)
                setPadding(dp(14), dp(8), dp(14), dp(8))
                layoutParams = LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(4), 0, dp(4), 0) }
                setOnClickListener { syncDoc(); activeDoc = i; showEditor() }
                setOnLongClickListener {
                    syncDoc(); docs.removeAt(i)
                    activeDoc = if (docs.isEmpty()) -1 else minOf(activeDoc, docs.lastIndex)
                    if (docs.isEmpty()) openDoc(Doc("main.lai", LangPlugins.lailang.starter, "lailang")) else showEditor()
                    true
                }
            }
            tabs.addView(tab)
        }
        val addTab = TextView(this).apply {
            text = "+"; textSize = 18f; setTextColor(green); typeface = Typeface.DEFAULT_BOLD
            setPadding(dp(14), dp(6), dp(14), dp(6))
            setOnClickListener { newFileDialog() }
        }
        tabs.addView(addTab)
        tabsScroll.addView(tabs); col.addView(tabsScroll)

        val doc = currentDoc() ?: Doc("main.lai", "", "lailang").also { docs.add(it); activeDoc = 0 }
        val lang = LangPlugins.byId(doc.langId)

        // toolbar
        val bar = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(10), dp(2), dp(10), dp(6)) }
        fun toolBtn(text: String, color: Int, fn: () -> Unit) = Button(this).apply {
            this.text = text; setTextColor(Color.WHITE); textSize = 13f
            background = gradient(color, shiftColor(color), 40f)
            setOnClickListener { fn() }
            layoutParams = LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(3), 0, dp(3), 0) }
        }
        bar.addView(toolBtn("▶ " + I18n.s("run"), green) { runCurrent() })
        bar.addView(toolBtn("■", 0xFFE53935.toInt()) { io.execute { try { LailangEngine.stop() } catch (e: Exception) {} } })
        bar.addView(toolBtn("💾", cyan) { syncDoc(); saveDoc(doc); toast("Tsajjel ✓") })
        bar.addView(toolBtn("🔎", 0xFF7C4DFF.toInt()) { findReplaceDialog() })
        bar.addView(toolBtn("↗", 0xFFFF9100.toInt()) { syncDoc(); shareText(doc.title, doc.text) })
        bar.addView(toolBtn(lang.name, lang.color) { languagePicker() })
        bar.addView(toolBtn("☰ Outline", 0xFF00897B.toInt()) { showOutline() })
        bar.addView(toolBtn("⌘", 0xFF00BFA5.toInt()) { showCommandPalette() })
        val barScroll = HorizontalScrollView(this); barScroll.addView(bar); col.addView(barScroll)

        // editor with gutter
        val editorRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            background = rounded(if (dark) 0xFF0D1526.toInt() else 0xFF101A2E.toInt(), 20f)
            layoutParams = LinearLayout.LayoutParams(-1, 0, 1.6f).apply { setMargins(dp(10), 0, dp(10), dp(6)) }
        }
        val fontSize = prefs.getFloat("font_size", 15f)
        gutter = TextView(this).apply {
            typeface = Typeface.MONOSPACE; textSize = fontSize; setTextColor(0xFF5B7186.toInt())
            gravity = Gravity.TOP or Gravity.END; setPadding(dp(8), dp(12), dp(6), dp(12))
        }
        editor = EditText(this).apply {
            setText(doc.text); typeface = Typeface.MONOSPACE; textSize = fontSize
            setTextColor(0xFFF2F7FF.toInt()); setBackgroundColor(Color.TRANSPARENT)
            gravity = Gravity.TOP or Gravity.START
            setPadding(dp(8), dp(12), dp(12), dp(12))
            isHorizontalScrollBarEnabled = true
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                    InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            setHorizontallyScrolling(true)
        }
        editorRow.addView(gutter)
        editorRow.addView(editor, LinearLayout.LayoutParams(0, -1, 1f))
        col.addView(editorRow)
        updateGutter()
        editor?.setOnScrollChangeListener { _, _, scrollY, _, _ -> gutter?.scrollY = scrollY }
        editor?.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun afterTextChanged(s: Editable?) {
                if (applyingHighlight) return
                updateGutter()
                highlightRunnable?.let { handler.removeCallbacks(it) }
                highlightRunnable = Runnable { applyHighlight() }
                handler.postDelayed(highlightRunnable!!, 350)
                saveRunnable?.let { handler.removeCallbacks(it) }
                saveRunnable = Runnable { syncDoc(); saveDoc(doc) }  // auto-save
                handler.postDelayed(saveRunnable!!, 1500)
            }
        })
        applyHighlight()

        // symbol shortcut bar (phone typing)
        val symScroll = HorizontalScrollView(this)
        val syms = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(8), 0, dp(8), dp(4)) }
        listOf("    ", ":", "(", ")", "\"", "'", "=", "+", "-", "*", "/", "<", ">", "[", "]", "{", "}", "#", "_", ".", ",")
            .forEach { sym ->
                syms.addView(TextView(this).apply {
                    text = if (sym == "    ") "⇥" else sym; textSize = 16f; setTextColor(fg)
                    typeface = Typeface.MONOSPACE; background = rounded(card, 28f)
                    setPadding(dp(16), dp(8), dp(16), dp(8))
                    layoutParams = LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(3), 0, dp(3), 0) }
                    setOnClickListener { insertAtCursor(sym) }
                })
            }
        symScroll.addView(syms); col.addView(symScroll)

        // output / preview
        col.addView(label(I18n.s("output"), 13f, muted, true).apply { setPadding(dp(16), dp(2), 0, dp(2)) })
        val outScroll = ScrollView(this).apply {
            background = rounded(card, 20f)
            layoutParams = LinearLayout.LayoutParams(-1, 0, 1f).apply { setMargins(dp(10), 0, dp(10), dp(10)) }
        }
        outputView = TextView(this).apply {
            typeface = Typeface.MONOSPACE; textSize = 14f; setTextColor(fg)
            setPadding(dp(14), dp(10), dp(14), dp(10)); setTextIsSelectable(true)
            text = prefs.getString("last_output", "") ?: ""
        }
        outScroll.addView(outputView); col.addView(outScroll)
        preview = null
        content.addView(col)
    }

    private fun insertAtCursor(sym: String) {
        val e = editor ?: return
        val pos = e.selectionStart.coerceAtLeast(0)
        e.text.insert(pos, sym)
    }

    private fun updateGutter() {
        val lines = (editor?.text?.count { it == '\n' } ?: 0) + 1
        gutter?.text = (1..lines).joinToString("\n")
    }

    private fun syncDoc() {
        val d = currentDoc() ?: return
        editor?.let { d.text = it.text.toString() }
    }

    private fun saveDoc(doc: Doc) {
        io.execute {
            try {
                when {
                    doc.path != null -> File(doc.path!!).apply { parentFile?.mkdirs() }.writeText(doc.text)
                    doc.uri != null -> contentResolver.openOutputStream(Uri.parse(doc.uri), "wt")?.use { it.write(doc.text.toByteArray()) }
                }
            } catch (e: Exception) { }
        }
    }

    private fun applyHighlight() {
        val e = editor ?: return
        val doc = currentDoc() ?: return
        val lang = LangPlugins.byId(doc.langId)
        val text = e.text ?: return
        applyingHighlight = true
        try {
            text.getSpans(0, text.length, ForegroundColorSpan::class.java).forEach { text.removeSpan(it) }
            val src = text.toString()
            fun span(regex: Regex, color: Int) {
                regex.findAll(src).forEach { m ->
                    text.setSpan(ForegroundColorSpan(color), m.range.first, m.range.last + 1,
                        Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                }
            }
            // strings, numbers, keywords, builtins, comments (comments last = on top)
            span(Regex("\"(?:[^\"\\\\]|\\\\.)*\"|'(?:[^'\\\\]|\\\\.)*'"), 0xFFFFD54F.toInt())
            span(Regex("\\b\\d+(\\.\\d+)?\\b"), 0xFFFF8A65.toInt())
            if (lang.keywords.isNotEmpty())
                span(Regex("\\b(" + lang.keywords.joinToString("|") { Regex.escape(it) } + ")\\b"), 0xFF69F0AE.toInt())
            if (lang.builtins.isNotEmpty())
                span(Regex("\\b(" + lang.builtins.joinToString("|") { Regex.escape(it) } + ")\\b"), 0xFF40C4FF.toInt())
            val comment = Regex.escape(lang.lineComment)
            span(Regex("$comment.*"), 0xFF78909C.toInt())
            if (lang.id == "html") span(Regex("</?[a-zA-Z][^>]*>"), 0xFF69F0AE.toInt())
        } catch (ex: Exception) { }
        applyingHighlight = false
    }

    private fun newFileDialog() {
        val names = LangPlugins.all.map { "${it.name}  (.${it.extensions[0]})" }.toTypedArray()
        AlertDialog.Builder(this).setTitle("+ File")
            .setItems(names) { _, i ->
                val lang = LangPlugins.all[i]
                nameDialog("+ File", "main.${lang.extensions[0]}") { name ->
                    if (name.isNotBlank())
                        openDoc(Doc(name, lang.starter, LangPlugins.forFileName(name).id))
                }
            }.show()
    }

    private fun languagePicker() {
        val doc = currentDoc() ?: return
        AlertDialog.Builder(this).setTitle("Language")
            .setItems(LangPlugins.all.map { it.name + if (it.runner == RunnerType.COMING_SOON) "  •  soon" else "" }.toTypedArray()) { _, i ->
                syncDoc(); doc.langId = LangPlugins.all[i].id; showEditor()
            }.show()
    }

    private fun findReplaceDialog() {
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(20), dp(10), dp(20), 0) }
        val find = EditText(this).apply { hint = "Find / قلب" }
        val repl = EditText(this).apply { hint = "Replace / بدّل" }
        box.addView(find); box.addView(repl)
        AlertDialog.Builder(this).setTitle("🔎").setView(box)
            .setPositiveButton("Find") { _, _ ->
                val q = find.text.toString(); val e = editor ?: return@setPositiveButton
                val idx = e.text.toString().indexOf(q, e.selectionEnd.coerceAtLeast(0))
                if (idx >= 0) { e.requestFocus(); e.setSelection(idx, idx + q.length) } else toast("Walo")
            }
            .setNeutralButton("Replace all") { _, _ ->
                val e = editor ?: return@setNeutralButton
                val q = find.text.toString(); if (q.isEmpty()) return@setNeutralButton
                val count = e.text.toString().split(q).size - 1
                e.setText(e.text.toString().replace(q, repl.text.toString()))
                toast("$count ✓")
            }
            .setNegativeButton("✕", null).show()
    }

    // ---------- Run ----------
    private fun setOutput(text: String) {
        prefs.edit().putString("last_output", text).apply()
        runOnUiThread { outputView?.text = text }
    }

    private fun runCurrent() {
        prefs.edit().putInt("runs", prefs.getInt("runs", 0) + 1).apply()
        syncDoc()
        val doc = currentDoc() ?: return
        saveDoc(doc)
        val lang = LangPlugins.byId(doc.langId)
        when (lang.runner) {
            RunnerType.NATIVE_LAILANG -> {
                setOutput("⏳ ...")
                io.execute {
                    val work = doc.path?.let { File(it).parent } ?: filesDir.absolutePath
                    val out = try { LailangEngine.runCode(doc.text, work) }
                              catch (e: Exception) { "[Khata] ${e.message}" }
                    setOutput(out.ifBlank { "✓ (walo output)" })
                }
            }
            RunnerType.WEBVIEW_JS -> runJs(doc.text)
            RunnerType.WEBVIEW_HTML -> showPreview(doc.text)
            RunnerType.COMING_SOON -> {
                if (lang.id == "c") {
                    // Arduino: transpile current Lailang sketch if it looks like one, else note
                    toast(I18n.s("coming"))
                } else toast(I18n.s("coming"))
                setOutput(lang.name + ": " + I18n.s("coming"))
            }
        }
    }

    private fun runJs(code: String) {
        val wv = WebView(this)
        wv.settings.javaScriptEnabled = true
        val logs = StringBuilder()
        wv.addJavascriptInterface(object {
            @JavascriptInterface fun log(msg: String) { logs.append(msg).append("\n"); setOutput(logs.toString()) }
        }, "AndroidConsole")
        val wrapped = """
            <script>
            const _log = console.log;
            console.log = (...a) => { AndroidConsole.log(a.join(' ')); };
            window.onerror = (m) => AndroidConsole.log('[Khata] ' + m);
            try { ${code.replace("</script>", "<\\/script>")} } catch(e) { AndroidConsole.log('[Khata] ' + e.message); }
            </script>
        """.trimIndent()
        setOutput("⏳ JS ...")
        wv.loadDataWithBaseURL(null, wrapped, "text/html", "utf-8", null)
    }

    private fun showPreview(html: String) {
        content.removeAllViews()
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(bg) }
        val bar = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(12), dp(10), dp(12), dp(6)) }
        bar.addView(Button(this).apply {
            text = "‹ " + I18n.s("editor"); setTextColor(Color.WHITE)
            background = gradient(green, cyan, 40f)
            setOnClickListener { buildNav(2); showEditor() }
        })
        bar.addView(label("  HTML/CSS/JS Preview", 16f, fg, true))
        col.addView(bar)
        preview = WebView(this).apply {
            settings.javaScriptEnabled = true
            settings.domStorageEnabled = true
            loadDataWithBaseURL(null, html, "text/html", "utf-8", null)
        }
        col.addView(preview, LinearLayout.LayoutParams(-1, 0, 1f))
        content.addView(col)
    }

    // ---------- Examples / Lessons / Libraries ----------
    private fun showExamples() {
        val col = screen(I18n.s("examples"))
        LangPlugins.all.forEach { lang ->
            if (lang.examples.isEmpty()) return@forEach
            col.addView(label(lang.name, 18f, fg, true).apply { setPadding(dp(18), dp(12), dp(18), dp(2)) })
            lang.examples.forEach { (title, code) ->
                col.addView(cardRow(lang.glyph, lang.color, title, lang.name) {
                    openDoc(Doc("example.${lang.extensions[0]}", code, lang.id))
                })
            }
        }
        col.addView(label("Lailang projects", 18f, fg, true).apply { setPadding(dp(18), dp(14), dp(18), dp(2)) })
        assets.list("examples")?.sorted()?.forEach { name ->
            col.addView(cardRow("</>", green, name, "Lailang") {
                val code = assets.open("examples/$name").bufferedReader().readText()
                openDoc(Doc(name, code, "lailang"))
            })
        }
    }

    private data class Lesson(val title: String, val body: String, val code: String)
    private val lessons = listOf(
        Lesson("الحلقة 1: الطباعة والمتغيرات", "tba3 كتطبع فالشاشة. المتغير صندوق كنخزنو فيه قيمة: ism = \"Youssef\". nas() كتحوّل الرقم لنص.",
            "tba3(\"Salam! Ana Lailang\")\nism = \"Youssef\"\nomr = 20\ntba3(\"Ismi \" + ism)\ntba3(\"Omri \" + nas(omr))\n"),
        Lesson("الحلقة 2: الشروط ila / awla / wla", "ila = إلا، awla = ولا إلا، wla = وإلا. كنختارو شنو يوقع على حساب الشرط.",
            "noqta = 15\nila noqta >= 18:\n    tba3(\"Momtaz!\")\nawla noqta >= 10:\n    tba3(\"Najah\")\nwla:\n    tba3(\"Hawel marra okhra\")\n"),
        Lesson("الحلقة 3: الحلقات kol / madam", "kol كتعاود على عناصر، madam كتعاود حتى يولي الشرط غلط.",
            "kol i fi hata(1, 6):\n    tba3(\"Adad \" + nas(i))\n"),
        Lesson("الحلقة 4: القوائم", "القائمة كتجمع بزاف ديال القيم. zid كتزيد عنصر.",
            "maham = [\"qra\", \"kteb\", \"laab\"]\nzid(maham, \"nam\")\nkol m fi maham:\n    tba3(\"- \" + m)\n"),
        Lesson("الحلقة 5: النصوص والأرقام", "nas() رقم -> نص، raqm() نص -> رقم، tol() الطول.",
            "thaman = \"50\"\nmajmou3 = raqm(thaman) * 3\ntba3(\"Majmou3: \" + nas(majmou3))\ntba3(\"Tol ism: \" + nas(tol(\"Lailang\")))\n"),
        Lesson("الحلقة 6: الدوال dalla", "dalla كنصايبو دالة، rja3 كترجع النتيجة. بحال آلة حاسبة.",
            "dalla hisab(a, amaliya, b):\n    ila amaliya == \"+\":\n        rja3 a + b\n    wla:\n        rja3 a * b\n\ntba3(nas(hisab(10, \"+\", 5)))\ntba3(nas(hisab(10, \"*\", 5)))\n")
    )

    private fun showLessons() {
        val col = screen(I18n.s("lessons"))
        lessons.forEachIndexed { i, lesson ->
            col.addView(cardRow("${i + 1}", listOf(green, cyan, 0xFF7C4DFF.toInt(), 0xFFFF9100.toInt(), 0xFFE040FB.toInt(), 0xFF00BFA5.toInt())[i % 6],
                lesson.title, lesson.body.take(60) + "…") {
                AlertDialog.Builder(this).setTitle(lesson.title).setMessage(lesson.body)
                    .setPositiveButton("▶ جرّب") { _, _ -> openDoc(Doc("lesson${i + 1}.lai", lesson.code, "lailang")) }
                    .setNegativeButton("✕", null).show()
            })
        }
    }

    private fun showLibraries() {
        val col = screen(I18n.s("libraries"))
        val descs = mapOf(
            "chabaka.lai" to "الشبكات وفحص المنافذ", "toghrat.lai" to "فحص الثغرات وتقرير الخطر",
            "antivirus.lai" to "فحص الملفات والحجر", "himaya.lai" to "تقوية الأمان وسلامة الملفات",
            "ittisal_amin.lai" to "اتصال آمن بالمصادقة والتشفير", "fakkh.lai" to "مصيدة تسجيل محاولات الدخول")
        assets.list("libs")?.sorted()?.forEach { name ->
            col.addView(cardRow("⛨", 0xFFE040FB.toInt(), name.removeSuffix(".lai"), descs[name] ?: "") {
                val code = assets.open("libs/$name").bufferedReader().readText()
                openDoc(Doc(name, code, "lailang"))
            })
        }
        col.addView(label("jib chabaka  •  mn toghrat jib taqrir_toghrat", 13f, muted)
            .apply { setPadding(dp(18), dp(12), dp(18), 0) })
    }

    // ---------- More / Settings ----------
    private fun showMore() {
        val col = screen(I18n.s("more"))
        col.addView(cardRow(">_", 0xFF263238.toInt(), I18n.s("terminal"), "Linux + lailang") { showTerminal() })
        col.addView(cardRow("✎", 0xFFFF9100.toInt(), I18n.s("lessons"), "") { showLessons() })
        col.addView(cardRow("⛨", 0xFFE040FB.toInt(), I18n.s("libraries"), "") { showLibraries() })
        col.addView(cardRow("✂", cyan, "Snippets", "قوالب جاهزة") { showSnippets() })
        col.addView(cardRow("⌘", 0xFF00BFA5.toInt(), "Command Palette", "قلب على أي حاجة بسرعة") { showCommandPalette() })
        col.addView(cardRow("▤", 0xFFFF6D00.toInt(), "Templates", "مشاريع جاهزة: ويب، لعبة، بوت، أردوينو") { showTemplates() })
        col.addView(cardRow("⚡", 0xFF009688.toInt(), "Arduino Mode", "حوّل لايلانغ لـ C + اختيار اللوحة") { showArduino() })
        col.addView(cardRow("📦", 0xFF5E35B1.toInt(), "laipm Packages", "مكتبات المركز") { showPackages() })
        col.addView(cardRow("🤖", 0xFF1E88E5.toInt(), "مساعد لايلانغ", "شرح الأخطاء والدروس") { showAssistant() })
        col.addView(cardRow("📊", 0xFF43A047.toInt(), "إحصائيات وإنجازات", "") { showStats() })
        col.addView(cardRow("🗜", 0xFF6D4C41.toInt(), "تصدير المشروع ZIP", "") { exportProjectZip() })
        col.addView(cardRow("⚙", 0xFF546E7A.toInt(), I18n.s("settings"), "") { showSettings() })
        col.addView(cardRow("ℹ", green, "Laidroid 5.0", "Lailang 8.0 • برمج بلغتك") {
            AlertDialog.Builder(this).setTitle("Laidroid 5.0")
                .setMessage("Lailang 8.0.0 (Apex Production Edition)\n\nالموقع: otmantiknolo-dot.github.io/lailang-V1\nالمحرر: .../editor.html\n\nبرمج بلغتك 🔥")
                .setPositiveButton("OK", null).show()
        })
    }

    private fun showSnippets() {
        val snippets = listOf(
            "Web server" to "dalla handler(req):\n    rja3 {\"status\": 200, \"type\": \"text/html\", \"body\": \"<h1>Salam Lailang</h1>\"}\n\nhttp_server(8080, handler)\n",
            "تشفير رسالة" to "moftah = achwa2i_amin(32)\nsirri = chaffer(\"risala sirriya\", moftah)\ntba3(sirri)\ntba3(fekk_chifra(sirri, moftah))\n",
            "Arduino Blink" to "led = 13\ndalla ibda():\n    pin_mode(led, \"khrej\")\ndalla dawr():\n    kteb_raqmi(led, \"ch3el\")\n    tsenna(1000)\n    kteb_raqmi(led, \"tfi\")\n    tsenna(1000)\n",
            "HTML page" to LangPlugins.html.starter,
            "JS fetch" to "fetch('https://api.github.com/repos/otmantiknolo-dot/lailang-V1')\n  .then(r => r.json())\n  .then(d => console.log(d.full_name + ' ★' + d.stargazers_count));\n"
        )
        val col = screen("Snippets")
        snippets.forEach { (title, code) ->
            col.addView(cardRow("✂", cyan, title, "") {
                val lang = when { title.startsWith("HTML") -> "html"; title.startsWith("JS") -> "javascript"; else -> "lailang" }
                openDoc(Doc("snippet.${LangPlugins.byId(lang).extensions[0]}", code, lang))
            })
        }
    }

    private fun showSettings() {
        val col = screen(I18n.s("settings"))
        col.addView(cardRow("◐", 0xFF7C4DFF.toInt(), "Theme / المظهر",
            when (prefs.getString("theme", "system")) { "dark" -> "Dark"; "light" -> "Light"; else -> "System / يتبع الهاتف" }) {
            AlertDialog.Builder(this).setTitle("Theme")
                .setItems(arrayOf("System / يتبع الهاتف", "Dark / كحل", "Light / أبيض")) { _, i ->
                    prefs.edit().putString("theme", listOf("system", "dark", "light")[i]).apply(); recreate()
                }.show()
        })
        col.addView(cardRow("A", cyan, "Font size / حجم الخط", prefs.getFloat("font_size", 15f).toInt().toString()) {
            AlertDialog.Builder(this).setTitle("Font size")
                .setItems(arrayOf("13", "15", "17", "19")) { _, i ->
                    prefs.edit().putFloat("font_size", listOf(13f, 15f, 17f, 19f)[i]).apply(); showSettings()
                }.show()
        })
        col.addView(cardRow("🌐", green, "UI language / لغة الواجهة", I18n.lang) {
            AlertDialog.Builder(this).setTitle("Language")
                .setItems(arrayOf("الدارجة", "العربية", "Français", "English")) { _, i ->
                    I18n.lang = listOf("darija", "ar", "fr", "en")[i]
                    prefs.edit().putString("ui_lang", I18n.lang).apply(); recreate()
                }.show()
        })
    }

    // ---------- Terminal ----------
    private var shell: java.lang.Process? = null
    private var shellWriter: java.io.BufferedWriter? = null
    private var termView: TextView? = null
    private val termHistory = mutableListOf<String>()
    private var termHistIdx = -1

    private fun showTerminal() {
        content.removeAllViews()
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(0xFF0A0F1A.toInt()) }
        col.addView(label(">  " + I18n.s("terminal") + "  •  Linux (Android kernel)", 16f, 0xFF69F0AE.toInt(), true)
            .apply { setPadding(dp(16), dp(12), dp(16), dp(6)) })
        val scroll = ScrollView(this).apply { layoutParams = LinearLayout.LayoutParams(-1, 0, 1f) }
        termView = TextView(this).apply {
            typeface = Typeface.MONOSPACE; textSize = 13.5f; setTextColor(0xFFD6F5E3.toInt())
            setPadding(dp(16), dp(8), dp(16), dp(8)); setTextIsSelectable(true)
            text = "Laidroid Terminal — Android / Linux\nkteb 'help' bach tchouf l-awamir\n\$ "
        }
        scroll.addView(termView); col.addView(scroll)
        val inputRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(dp(10), dp(6), dp(10), dp(10)) }
        val input = EditText(this).apply {
            hint = "ls / lailang main.lai / help"; typeface = Typeface.MONOSPACE
            setTextColor(Color.WHITE); setHintTextColor(0xFF5B7186.toInt())
            background = rounded(0xFF16213A.toInt(), 36f); setPadding(dp(18), dp(10), dp(18), dp(10))
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            layoutParams = LinearLayout.LayoutParams(0, -2, 1f)
        }
        fun termBtn(text: String, fn: () -> Unit) = Button(this).apply {
            this.text = text; setTextColor(Color.WHITE); background = gradient(green, cyan, 40f)
            setOnClickListener { fn() }
            layoutParams = LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(6), 0, 0, 0) }
        }
        inputRow.addView(input)
        inputRow.addView(termBtn("⬆") {
            if (termHistory.isNotEmpty()) {
                termHistIdx = (termHistIdx - 1).coerceAtLeast(0)
                input.setText(termHistory[termHistIdx]); input.setSelection(input.text.length)
            }
        })
        inputRow.addView(termBtn("▶") {
            val cmd = input.text.toString().trim()
            if (cmd.isNotEmpty()) { termHistory.add(cmd); termHistIdx = termHistory.size }
            input.setText("")
            runTermCommand(cmd, scroll)
        })
        col.addView(inputRow)
        content.addView(col)
        ensureShell()
    }

    private fun termAppend(text: String, scroll: ScrollView? = null) {
        runOnUiThread {
            termView?.append(text)
            scroll?.post { scroll.fullScroll(View.FOCUS_DOWN) }
        }
    }

    private fun ensureShell() {
        if (shell != null && try { shell!!.exitValue(); false } catch (e: IllegalThreadStateException) { true }) return
        io.execute {
            try {
                val pb = ProcessBuilder("/system/bin/sh")
                    .directory(filesDir).redirectErrorStream(true)
                pb.environment()["HOME"] = filesDir.absolutePath
                pb.environment()["TERM"] = "xterm"
                shell = pb.start()
                shellWriter = shell!!.outputStream.bufferedWriter()
                val reader = shell!!.inputStream.bufferedReader()
                val buf = CharArray(2048)
                while (true) {
                    val n = reader.read(buf)
                    if (n < 0) break
                    termAppend(String(buf, 0, n))
                }
            } catch (e: Exception) { termAppend("[shell khata] ${e.message}\n") }
        }
    }

    private fun runTermCommand(cmd: String, scroll: ScrollView) {
        termAppend(cmd + "\n", scroll)
        when {
            cmd.isEmpty() -> termAppend("\$ ", scroll)
            cmd == "clear" -> runOnUiThread { termView?.text = "\$ " }
            cmd == "help" -> termAppend(
                "Linux: ls cd pwd cat mkdir echo rm cp mv uname id env\n" +
                "Lailang: lailang <file.lai> | lailang --version | lailang arduino <sketch.lai> [--board uno]\n" +
                "clear: msa7 chacha\n\$ ", scroll)
            cmd == "lailang --version" || cmd == "lailang -v" ->
                io.execute { termAppend(try { LailangEngine.version() } catch (e: Exception) { "Lailang 8.0.0" } + "\n\$ ", scroll) }
            cmd.startsWith("lailang arduino ") -> {
                val file = cmd.removePrefix("lailang arduino ").trim().split(" ").first()
                val board = Regex("--board\\s+(\\w+)").find(cmd)?.groupValues?.get(1) ?: "uno"
                io.execute {
                    val f = File(filesDir, file)
                    val out = if (f.exists()) try { LailangEngine.transpileArduino(f.readText(), board) }
                              catch (e: Exception) { "[Khata] ${e.message}" }
                              else "[Khata] ma lqinach $file"
                    termAppend(out + "\n\$ ", scroll)
                }
            }
            cmd.startsWith("lailang ") -> {
                val file = cmd.removePrefix("lailang ").trim().split(" ").first()
                io.execute {
                    val f = File(filesDir, file)
                    val out = if (f.exists()) try { LailangEngine.runCode(f.readText(), f.parent ?: filesDir.absolutePath) }
                              catch (e: Exception) { "[Khata] ${e.message}" }
                              else "[Khata] ma lqinach $file (jarreb: ls)"
                    termAppend(out + "\n\$ ", scroll)
                }
            }
            else -> io.execute {
                try {
                    ensureShell()
                    shellWriter?.apply { write(cmd + "\n"); write("echo -n '\\$ '\n"); flush() }
                } catch (e: Exception) { termAppend("[Khata] ${e.message}\n\$ ", scroll) }
            }
        }
    }


    // ---------- Giant features ----------
    private fun showCommandPalette() {
        val commands = listOf(
            "▶ شغّل الكود" to { buildNav(2); showEditor(); runCurrent() },
            "+ مشروع جديد" to { newProjectDialog() },
            "▦ فتح مجلد مشروع" to { pickFolder() },
            ">_ التيرمينال" to { showTerminal() },
            "✎ الدروس" to { showLessons() },
            "★ الأمثلة" to { buildNav(3); showExamples() },
            "⛨ المكتبات" to { showLibraries() },
            "▤ Templates" to { showTemplates() },
            "⚡ Arduino Mode" to { showArduino() },
            "📦 laipm Packages" to { showPackages() },
            "⚙ الإعدادات" to { showSettings() }
        )
        val input = EditText(this).apply { hint = "kteb ach bghiti... / اكتب ما تريد" }
        val list = ListView(this)
        var filtered = commands
        fun refresh(q: String) {
            filtered = commands.filter { it.first.contains(q, ignoreCase = true) }
            list.adapter = ArrayAdapter(this@MainActivity, android.R.layout.simple_list_item_1, filtered.map { it.first })
        }
        refresh("")
        input.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) { refresh(s?.toString() ?: "") }
            override fun afterTextChanged(s: Editable?) {}
        })
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(16), dp(8), dp(16), 0) }
        box.addView(input); box.addView(list, LinearLayout.LayoutParams(-1, dp(380)))
        val dlg = AlertDialog.Builder(this).setTitle("⌘ Command Palette").setView(box).create()
        list.setOnItemClickListener { _, _, i, _ -> dlg.dismiss(); filtered[i].second() }
        dlg.show()
    }

    private fun showTemplates() {
        val templates = listOf(
            Triple("🌐 تطبيق ويب", "سيرفر + API بلايلانغ",
                "dalla handler(req):\n    ila req[\"path\"] == \"/\":\n        rja3 {\"status\": 200, \"type\": \"text/html\", \"body\": \"<h1>Salam Lailang</h1>\"}\n    rja3 {\"status\": 404, \"type\": \"text/plain\", \"body\": \"ma kaynch\"}\n\nhttp_server(8080, handler)\n"),
            Triple("🎮 لعبة خمن الرقم", "madam + achwa2i",
                "sirri = achwa2i(1, 10)\ntba3(\"khammen raqm bin 1 w 10\")\nila sirri > 5:\n    tba3(\"telmih: kbir\")\nwla:\n    tba3(\"telmih: sghir\")\ntba3(\"jawb: \" + nas(sirri))\n"),
            Triple("🤖 بوت يجاوب", "شروط ونصوص",
                "risala = \"salam\"\nila risala == \"salam\":\n    tba3(\"Wa alaykom salam! Kif dayr?\")\nawla risala == \"bye\":\n    tba3(\"Bslama!\")\nwla:\n    tba3(\"Ma fhemtch, 3awed\")\n"),
            Triple("⛨ فاحص أمان", "مكتبة toghrat",
                "jib chabaka\nmn toghrat jib taqrir_toghrat\nnatija = msah_machhour(\"127.0.0.1\")\ntaqrir_toghrat(natija)\n"),
            Triple("⚡ Poubelle intelligente", "أردوينو: حساس + سيرفو + LCD",
                "trig = 12\necho = 11\ndalla ibda():\n    pin_mode(trig, \"khrej\")\n    pin_mode(echo, \"dkhel\")\n    servo_rbet(servo_ghta, 9)\ndalla dawr():\n    masafa_cm = masafa(trig, echo)\n    ila masafa_cm > 0 w masafa_cm < 20:\n        servo_zawiya(servo_ghta, 90)\n        tsenna(3000)\n        servo_zawiya(servo_ghta, 0)\n    tsenna(200)\n"),
            Triple("🧠 شبكة عصبية XOR", "ذكاء اصطناعي",
                "namodaj = ai_namodaj([2, 4, 1])\ntba3(\"kandreb namodaj XOR...\")\n")
        )
        val col = screen("Templates / قوالب")
        templates.forEach { (title, sub, code) ->
            col.addView(cardRow("▤", 0xFFFF6D00.toInt(), title, sub) {
                openDoc(Doc("template.lai", code, "lailang"))
            })
        }
    }

    private fun showArduino() {
        val col = screen("⚡ Arduino Mode")
        val boards = listOf("uno", "nano", "mega", "leonardo", "esp32", "esp8266")
        var board = prefs.getString("board", "uno") ?: "uno"
        col.addView(cardRow("▣", 0xFF009688.toInt(), "اللوحة: $board", "Uno • Nano • Mega • ESP32...") {
            AlertDialog.Builder(this).setTitle("Board")
                .setItems(boards.toTypedArray()) { _, i ->
                    board = boards[i]; prefs.edit().putString("board", board).apply(); showArduino()
                }.show()
        })
        col.addView(cardRow("⇄", green, "حوّل الكود الحالي لـ C", currentDoc()?.title ?: "main.lai") {
            syncDoc()
            val doc = currentDoc()
            if (doc == null) toast("ftah sketch awal")
            else io.execute {
                val ino = try { LailangEngine.transpileArduino(doc.text, board) }
                          catch (e: Exception) { "[Khata] ${e.message}" }
                runOnUiThread { openDoc(Doc(doc.title.removeSuffix(".lai") + ".ino", ino, "c")) }
            }
        })
        col.addView(cardRow("📟", cyan, "Serial Monitor", "قريباً: يحتاج USB OTG") {
            toast("Serial Monitor: coming soon (USB OTG)")
        })
        col.addView(label("kteb sketch b Lailang: dalla ibda() = setup, dalla dawr() = loop", 13f, muted)
            .apply { setPadding(dp(18), dp(12), dp(18), 0) })
    }

    private fun showPackages() {
        val hub = listOf("ai", "amniyat", "arduino", "atlas", "bot", "cli", "crypto_net", "csv",
            "hisab", "lista_tools", "logger", "nass", "orm", "session", "valid", "web")
        val installed = assets.list("libs")?.map { it.removeSuffix(".lai") } ?: emptyList()
        val col = screen("📦 laipm Packages")
        col.addView(label("مثبتة في التطبيق", 17f, fg, true).apply { setPadding(dp(18), dp(6), dp(18), dp(2)) })
        installed.forEach { name ->
            col.addView(cardRow("✓", green, name, "jib $name") { showLibraries() })
        }
        col.addView(label("مركز الوحدات (hub)", 17f, fg, true).apply { setPadding(dp(18), dp(14), dp(18), dp(2)) })
        hub.filter { it !in installed }.forEach { name ->
            col.addView(cardRow("📦", 0xFF5E35B1.toInt(), name, "laipm install $name") {
                toast("laipm install $name — coming soon")
            })
        }
    }

    private fun showAssistant() {
        val topics = listOf(
            "شنو هي tba3؟" to "tba3 كتطبع فالشاشة: tba3(\"Salam\") كتبيّن Salam. هي print بالإنجليزية.",
            "كيفاش نصايب متغير؟" to "ism = \"Youssef\" — المتغير صندوق فيه قيمة. الأرقام بلا علامات: omr = 20.",
            "علاش الخطأ nas؟" to "ما يمكنش تجمع نص مع رقم مباشرة. استعمل nas(omr) باش تحوّل الرقم لنص أولاً.",
            "شنو هي dalla؟" to "dalla كنصايبو دالة: dalla hisab(a, b): ثم rja3 a + b. كنعيطو ليها hisab(2, 3).",
            "كيفاش نشغل سيرفر؟" to "http_server(8080, handler) ودالة handler كترجع {status, type, body}.",
            "فين نجرب بلا تثبيت؟" to "محرر الويب: otmantiknolo-dot.github.io/lailang-V1/editor.html"
        )
        val col = screen("🤖 مساعد لايلانغ")
        topics.forEach { (q, a) ->
            col.addView(cardRow("؟", 0xFF1E88E5.toInt(), q, "") {
                AlertDialog.Builder(this).setTitle(q).setMessage(a).setPositiveButton("OK", null).show()
            })
        }
        col.addView(cardRow("✎", 0xFFFF9100.toInt(), "الدروس كاملة", "") { showLessons() })
    }

    private fun showStats() {
        val totalLines = docs.sumOf { it.text.count { c -> c == '\n' } + 1 }
        val runs = prefs.getInt("runs", 0)
        val col = screen("📊 إحصائيات وإنجازات")
        col.addView(cardRow("≡", green, "أسطر مفتوحة دابا", "$totalLines"))
        col.addView(cardRow("▶", cyan, "مرات التشغيل", "$runs"))
        col.addView(cardRow("📁", 0xFF7C4DFF.toInt(), "ملفات مفتوحة", "${docs.size}"))
        val badges = listOf(
            "🌱 أول كود" to (totalLines > 0), "▶ أول تشغيل" to (runs > 0),
            "🔥 10 تشغيلات" to (runs >= 10), "📚 100 سطر" to (totalLines >= 100))
        badges.forEach { (name, got) ->
            col.addView(cardRow(if (got) "🏆" else "🔒", if (got) 0xFFFFB300.toInt() else 0xFF546E7A.toInt(),
                name, if (got) "تحقق ✓" else "باقي"))
        }
    }

    private fun exportProjectZip() {
        io.execute {
            try {
                val dir = appProjectDir ?: File(filesDir, "projects")
                val zipFile = File(cacheDir, (dir.name) + ".zip")
                java.util.zip.ZipOutputStream(zipFile.outputStream()).use { zip ->
                    dir.walkTopDown().filter { it.isFile }.forEach { f ->
                        zip.putNextEntry(java.util.zip.ZipEntry(f.relativeTo(dir).path))
                        f.inputStream().use { it.copyTo(zip) }
                        zip.closeEntry()
                    }
                }
                runOnUiThread {
                    val uri = Uri.parse("content://$packageName.fileprovider/" + zipFile.name)
                    startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
                        type = "application/zip"; putExtra(Intent.EXTRA_STREAM, uri)
                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    }, zipFile.name))
                }
            } catch (e: Exception) { runOnUiThread { toast("[Khata] ${e.message}") } }
        }
    }

    private fun showOutline() {
        syncDoc()
        val doc = currentDoc() ?: return
        val lines = doc.text.lines()
        val items = lines.mapIndexedNotNull { i, line ->
            val t = line.trim()
            if (t.startsWith("dalla ") || t.startsWith("def ") || t.startsWith("klas ") ||
                t.startsWith("class ") || t.startsWith("function ") || t.startsWith("fn "))
                (i + 1) to t else null
        }
        if (items.isEmpty()) { toast("Walo outline"); return }
        AlertDialog.Builder(this).setTitle("☰ Outline")
            .setItems(items.map { "${it.first}: ${it.second}" }.toTypedArray()) { _, i ->
                val e = editor ?: return@setItems
                var pos = 0
                repeat(items[i].first - 1) { pos = doc.text.indexOf('\n', pos) + 1 }
                e.requestFocus(); e.setSelection(pos)
            }.show()
    }

    companion object {
        private const val REQ_TREE = 1001
        private const val REQ_IMPORT = 1002
    }
}
