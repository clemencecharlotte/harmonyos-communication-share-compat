// SPDX-License-Identifier: MIT
// A standalone in-memory event model. No device or transport integration.

const supportedKinds = new Set([
  'request', 'confirm', 'candidate', 'dispatch', 'observe', 'close',
]);

function validSession(value) {
  return Number.isSafeInteger(value) && value >= 0;
}

function validPeer(value) {
  return typeof value === 'string' && value.trim().length > 0;
}

export function createLinkReadiness({ controlSession, peer } = {}) {
  if (!validSession(controlSession) || !validPeer(peer)) {
    throw new TypeError('Expected a non-negative safe integer session and nonblank peer');
  }

  let phase = 'idle';
  let confirmed = false;
  let candidateSession = null;
  let dispatched = false;

  // True signals a single transition into ready, not continued readiness.
  function handle(event) {
    if (
      event === null ||
      typeof event !== 'object' ||
      Array.isArray(event) ||
      !supportedKinds.has(event.kind) ||
      !validSession(event.session) ||
      !validPeer(event.peer) ||
      event.peer !== peer ||
      phase === 'closed'
    ) {
      return false;
    }

    const { kind, session } = event;

    if (kind === 'close') {
      if (session === controlSession || session === candidateSession) {
        phase = 'closed';
      }
      return false;
    }

    if (phase === 'ready') {
      return false;
    }

    if (kind === 'request') {
      if (session === controlSession && phase === 'idle') {
        phase = 'pending';
      }
      return false;
    }

    if (phase !== 'pending') {
      return false;
    }

    switch (kind) {
      case 'confirm':
        if (session === controlSession) {
          confirmed = true;
        }
        break;
      case 'candidate':
        // Bind one candidate per instance; duplicates or alternatives do
        // not change that binding.
        if (session !== controlSession && candidateSession === null) {
          candidateSession = session;
        }
        break;
      case 'dispatch':
        if (session === candidateSession) {
          dispatched = true;
        }
        break;
      case 'observe':
        if (confirmed && dispatched && session === candidateSession) {
          phase = 'ready';
          return true;
        }
        break;
    }
    return false;
  }

  return Object.freeze({
    handle,
    status: () => phase,
  });
}
