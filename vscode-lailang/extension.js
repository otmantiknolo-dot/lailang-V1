const vscode = require('vscode');

const KEYWORDS = [
  'ila', 'awla', 'wla', 'madam', 'kol', 'f', 'dir', 'rd', 'klas',
  'jib', 'mn', 'bhal', 'sah', 'ghalat', 'walo', 'w', 'aw', 'machi',
  'hbas', 'kml', 'jareb', 'khata', 'doz', 'armi', 'ana'
];

const BUILTINS = [
  'ktb', 'qra', 'hata', 'tol', 'naw', 'raqm', 'nas', 'jma', 'sghir', 'kbir',
  'zid', 'msah', 'qsam', 'lasaq', 'baddel_nas', 'kbir_harf', 'sghir_harf', 'kayn',
  'qra_milaf', 'ktb_milaf', 'json_l_nas', 'nas_l_json', 'qalab', 'http_server',
  'sqlaing_ftah', 'sqlaing_table', 'sqlaing_zid', 'sqlaing_jib', 'sqlaing_baddel', 'sqlaing_msah'
];

function activate(context) {
  const runCmd = vscode.commands.registerCommand('lailang.runFile', () => {
    const editor = vscode.window.activeTextEditor;
    if (!editor) return;
    editor.document.save().then(() => {
      const filePath = editor.document.fileName;
      let terminal = vscode.window.terminals.find(t => t.name === 'Lailang');
      if (!terminal) terminal = vscode.window.createTerminal('Lailang');
      terminal.show();
      terminal.sendText(`lailang "${filePath}"`);
    });
  });

  const provider = vscode.languages.registerCompletionItemProvider('lailang', {
    provideCompletionItems() {
      const items = [];
      KEYWORDS.forEach(k => items.push(new vscode.CompletionItem(k, vscode.CompletionItemKind.Keyword)));
      BUILTINS.forEach(b => items.push(new vscode.CompletionItem(b, vscode.CompletionItemKind.Function)));
      return items;
    }
  });

  context.subscriptions.push(runCmd, provider);
}

function deactivate() {}
module.exports = { activate, deactivate };
