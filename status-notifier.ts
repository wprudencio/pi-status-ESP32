/**
 * status-notifier.ts
 *
 * A pi extension that forwards EVERY pi lifecycle event to a webhook URL.
 * No filtering, no mapping — whatever pi emits, you receive.
 *
 * ── Installation ─────────────────────────────────────────────────────────────
 * Copy to one of pi's auto-discovered extension directories:
 *   Global:       ~/.pi/agent/extensions/status-notifier.ts
 *   Project-only: .pi/extensions/status-notifier.ts
 *
 * ── Configuration ────────────────────────────────────────────────────────────
 *   PI_STATUS_WEBHOOK_URL   Your endpoint (required)
 *   PI_STATUS_SECRET        Optional — adds X-Pi-Secret header
 *
 */

import type { ExtensionAPI } from "@mariozechner/pi-coding-agent";

const WEBHOOK_URL = "http://192.168.0.235/status?event=";
const SECRET = process.env.PI_STATUS_SECRET ?? "";

function headers(): Record<string, string> {
  const h: Record<string, string> = { "Content-Type": "application/json" };
  if (SECRET) h["X-Pi-Secret"] = SECRET;
  return h;
}

async function send(eventName: string, data: unknown, session: string | null, signal?: AbortSignal) {
  if (!WEBHOOK_URL) return;
  try {
    const res = await fetch(`${WEBHOOK_URL}${eventName}`, {
      method: "POST",
      headers: headers(),
      signal,
    });
    if (!res.ok) console.error(`[status-notifier] HTTP ${res.status} for event="${eventName}"`);
  } catch (err) {
    if ((err as Error)?.name !== "AbortError")
      console.error("[status-notifier] Webhook error:", err);
  }
}

export default function (pi: ExtensionAPI) {
  const events = [
    "session_start",
    "session_shutdown",
    "session_before_switch",
    "session_before_fork",
    "session_before_compact",
    "session_compact",
    "session_before_tree",
    "session_tree",
    "resources_discover",
    "before_agent_start",
    "agent_start",
    "agent_end",
    "turn_start",
    "turn_end",
    "message_start",
    "message_update",
    "message_end",
    "tool_execution_start",
    "tool_execution_update",
    "tool_execution_end",
    "tool_call",
    "tool_result",
    "context",
    "before_provider_request",
    "model_select",
    "input",
    "user_bash",
  ] as const;

  for (const name of events) {
    pi.on(name as Parameters<typeof pi.on>[0], async (event, ctx) => {
      await send(name, event, ctx.sessionManager.getSessionFile() ?? null, ctx.signal);
    });
  }
}
