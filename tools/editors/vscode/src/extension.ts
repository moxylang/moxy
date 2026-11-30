import * as vscode from "vscode";
import { LanguageClient, type LanguageClientOptions, type ServerOptions, TransportKind } from "vscode-languageclient/node";

let client: LanguageClient | undefined;

function settings() {
  const cfg = vscode.workspace.getConfiguration("moxy");
  return {
    server: cfg.get<string>("server.path", "moxylsp"),
    compiler: cfg.get<string>("compiler.path", "moxy"),
    hints: cfg.get<boolean>("inlayHints.enabled", true),
  };
}

function create(): LanguageClient {
  const s = settings();
  const server: ServerOptions = {
    command: s.server,
    transport: TransportKind.stdio,
    options: { env: { ...process.env, MOXY_PATH: s.compiler } },
  };
  const options: LanguageClientOptions = {
    documentSelector: [{ scheme: "file", language: "moxy" }],
    middleware: {
      provideInlayHints: (doc, range, token, next) => (settings().hints ? next(doc, range, token) : []),
    },
  };
  return new LanguageClient("moxy", "Moxy Language Server", server, options);
}

async function start(context: vscode.ExtensionContext) {
  client = create();
  try {
    await client.start();
  } catch (err) {
    client = undefined;
    const open = "Open Settings";
    const pick = await vscode.window.showErrorMessage(
      `Could not start the Moxy language server (${settings().server}): ${err}. Install it with: make -C tools/moxylsp && cp tools/moxylsp/moxylsp ~/.local/bin/`,
      open,
    );
    if (pick === open) vscode.commands.executeCommand("workbench.action.openSettings", "moxy.server.path");
  }
  context.subscriptions.push({ dispose: () => void client?.stop() });
}

export async function activate(context: vscode.ExtensionContext) {
  context.subscriptions.push(
    vscode.commands.registerCommand("moxy.restartServer", async () => {
      await client?.stop();
      await start(context);
    }),
    vscode.workspace.onDidChangeConfiguration(async (e) => {
      if (e.affectsConfiguration("moxy.server") || e.affectsConfiguration("moxy.compiler")) {
        await client?.stop();
        await start(context);
      }
    }),
  );
  await start(context);
}

export async function deactivate() {
  await client?.stop();
}
