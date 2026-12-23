// Adapted from Agent Buddy's Claude and Codex adapters. Never forward raw hook JSON.
import {project} from './metadata.mjs';
import {connect} from 'node:net';

const events = {
  SessionStart: 'sessionStart', UserPromptSubmit: 'userPromptSubmitted', PreToolUse: 'preToolUse',
  PostToolUse: 'postToolUse', PostToolUseFailure: 'postToolUseFailure',
  PermissionRequest: 'notification', Elicitation: 'notification',
  Stop: 'agentStop', StopFailure: 'errorOccurred', Interrupt: 'sessionEnd',
  SessionEnd: 'sessionEnd', SubagentStart: 'subagentStart', SubagentStop: 'subagentStop'
};

export function normalize(agent, data) {
  const name = data.hook_event_name;
  if (!['claude','codex'].includes(agent) || typeof name !== 'string') return;
  const id = value => typeof value === 'string' && value.length && value.length <= 160
    ? agent + ':' + value : undefined;
  const sessionId = id(data.session_id);
  if (!sessionId) return;
  const payload = {sessionId, parentSessionId: id(data.parent_session_id),
                   subagentId: id(data.agent_id ?? data.subagent_id)};
  let event = Object.hasOwn(events, name) && events[name];
  if (name === 'Notification' && ['permission_prompt','elicitation_dialog',
      'elicitation_url_dialog','agent_needs_input'].includes(data.notification_type)) event = 'notification';
  if (['AskUserQuestion', 'ExitPlanMode', 'request_user_input'].includes(data.tool_name)) {
    payload.toolName = data.tool_name;
    if (name === 'PreToolUse') {
      event = 'notification';
      payload.waitingOn = [data.tool_name];
    }
  }
  if (name === 'Stop' && agent === 'codex') payload.clearAttention = true;
  if (event && !payload.parentSessionId && !name.startsWith('Subagent')) {
    if (data.cwd) payload.project = project(data.cwd);
    if (typeof data.model === 'string') payload.model = data.model.slice(0,80);
    if (agent === 'claude' && typeof data.session_title === 'string')
      payload.title = data.session_title.slice(0,160);
  }
  if (event) return {event, payload};
}

// A missing companion must never block the agent or return a hook decision.
if (import.meta.main) {
  setTimeout(() => process.exit(0), 750).unref();
  try {
    let input = '';
    for await (const chunk of process.stdin.setEncoding('utf8')) {
      if (input.length + chunk.length > 4 * 1024 * 1024) process.exit(0);
      input += chunk;
    }
    const message = normalize(process.argv[2], JSON.parse(input));
    if (message) {
      const socket = connect(process.argv[3]);
      socket.on('error', () => {});
      socket.end(JSON.stringify(message));
    }
  } catch { /* No output, even for malformed input. */ }
}
