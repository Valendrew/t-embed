// Focused fork of DanWahlin/agent-buddy 36253c4, daemon/src/state-coordinator.ts.
// See LICENSE. Keep independent turn results instead of the global completion pulse.
import { randomBytes } from 'node:crypto';

export class StateCoordinator {
    #number = 0;
    #sessions = new Map();
    #activeLeaseMs = 10 * 60_000;
    #attentionLeaseMs = 30 * 60_000;
    #subagentLeaseMs = 30 * 60_000;

    rows(now = Date.now(), withDetails = false) {
        const rows = [];
        for (const [id, session] of this.#sessions) {
            for (const [key, child] of session.subagents) {
                if (child.leaseUntil <= now) session.subagents.delete(key);
            }
            if (session.started === undefined) {
                if (now-session.lastSeenAt>=this.#activeLeaseMs) this.#sessions.delete(id);
                continue;
            }
            const state = session.attentionUntil > now ? 'attention'
                : session.activeUntil > now || session.subagents.size ? 'working'
                : session.finished ? 'finished' : 'disconnected';
            if ((state === 'finished' && now - session.lastSeenAt >= 60_000)
                || now - session.lastSeenAt >= 3_600_000) {
                this.#sessions.delete(id);
                continue;
            }
            const row = {id: session.alias, agent: id.split(':')[0], state};
            if (withDetails) row.details = {sessionId:id,started:session.started,number:session.number,
                ended:session.finished ? session.lastSeenAt : undefined,...session.details};
            rows.push(row);
        }
        const order = ['attention', 'working', 'finished', 'disconnected'];
        return rows.sort((a,b) => order.indexOf(a.state) - order.indexOf(b.state)).slice(0, 16);
    }

    handle(event, payload, now = Date.now()) {
        let sessionId = payload.parentSessionId ?? payload.sessionId;
        if (event === 'sessionEnd') {
            if (this.#sessions.get(sessionId)?.finished) return; // CLI exits immediately after Stop.
            this.#sessions.delete(sessionId);
            return;
        }
        const agentId = payload.subagentId;
        if (event === 'subagentStop' && !payload.parentSessionId && agentId) {
            for (const [id, row] of this.#sessions) {
                if (row.subagents.has(agentId)) sessionId = id;
            }
        }
        let session = this.#sessions.get(sessionId);
        if (!session) {
            if (event === 'subagentStop' || this.#sessions.size >= 128) return;
            session = {details:{}, alias: randomBytes(8).toString('hex'), subagents: new Map(),
                       activeUntil: 0, attentionUntil: 0};
            this.#sessions.set(sessionId, session);
        }
        session.lastSeenAt = now;
        for (const key of ['title','model','project']) {
            if (typeof payload[key] === 'string') session.details[key] = payload[key];
        }
        if (event === 'sessionStart') return;
        session.started ??= now;
        session.number ??= ++this.#number;
        if (event === 'subagentStart' || event === 'subagentStop') {
            const key = agentId ?? 'anonymous';
            const count = session.subagents.get(key)?.instances ?? 0;
            if (event === 'subagentStart') {
                if (!count && session.subagents.size >= 128) return;
                session.subagents.set(key, {instances: agentId ? 1 : count + 1,
                                             leaseUntil: now + this.#subagentLeaseMs});
            } else if (count > 1) {
                session.subagents.get(key).instances--;
            } else session.subagents.delete(key);
            return;
        }
        if (session.attentionUntil <= now) endWait(session);
        switch (event) {
            case 'userPromptSubmitted':
                session.activeUntil = now + this.#activeLeaseMs;
                endWait(session);
                session.finished = false;
                break;
            case 'preToolUse':
            case 'postToolUse':
            case 'postToolUseFailure':
                session.activeUntil = now + this.#activeLeaseMs;
                session.finished = false;
                if (!session.waitingOn || event !== 'preToolUse' && session.waitingOn.includes(payload.toolName)) {
                    endWait(session);
                }
                break;
            case 'notification':
            case 'errorOccurred':
                {
                    session.finished = false;
                    session.activeUntil = 0;
                    session.attentionUntil = now + this.#attentionLeaseMs;
                    session.attentionReason = event === 'errorOccurred' ? 'error' : 'input';
                    session.waitingOn = payload.waitingOn;
                    break;
                }
            case 'agentStop':
                session.activeUntil = 0;
                if (payload.clearAttention === true || session.attentionReason === 'error') endWait(session);
                session.finished = session.attentionUntil <= now;
                break;
        }
    }
}

function endWait(session) {
    session.attentionUntil = 0;
    delete session.waitingOn;
}
