/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Broker client authentication
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! Client authentication for the broker.
//!
//! Runs *inside* the TLS 1.3 session — the channel is already confidential,
//! so PSK comparison here never exposes tokens on the wire. Deliberately no
//! ML in the auth path (gesture/biometric ML is an anti-pattern for auth;
//! Windows Hello stays on the client side for its local cache).

use precall_proto::AuthMethod;
use sha2::{Digest, Sha256};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum AuthDecision {
    /// Client may proceed; carries the principal name for audit logs.
    Allow { principal: String },
    Reject { reason: String },
}

pub struct Authenticator {
    /// SHA-256 digests of allowed PSK tokens — tokens are never stored in
    /// plaintext after config load.
    psk_digests: Vec<[u8; 32]>,
    enrolled_certs: Vec<String>,
    allow_ntlm: bool,
    allow_any_client: bool,
    /// Loopback-only, no PSK configured: the broker is reachable from this
    /// machine alone, so any local caller is treated as this machine's user
    /// (the same posture as the API's loopback-open token mode).
    local_open: bool,
}

impl Authenticator {
    pub fn new(
        psk_tokens: &[String],
        enrolled_certs: &[String],
        allow_ntlm: bool,
        allow_any_client: bool,
    ) -> Self {
        Self {
            psk_digests: psk_tokens
                .iter()
                .map(|t| Sha256::digest(t.as_bytes()).into())
                .collect(),
            enrolled_certs: enrolled_certs.iter().map(|s| s.to_lowercase()).collect(),
            allow_ntlm,
            allow_any_client,
            local_open: false,
        }
    }

    /// Accept PSK authentication from any caller when the broker has no PSK
    /// configured and binds a loopback address. Set from the listen address,
    /// never from a client-controlled value.
    pub fn with_local_open(mut self, local_open: bool) -> Self {
        self.local_open = local_open;
        self
    }

    /// One fixed set of allowed client UUIDs (empty = any authenticated id).
    pub fn authenticate(&self, auth: &AuthMethod, client_id: &uuid::Uuid) -> AuthDecision {
        match auth {
            AuthMethod::Psk { token } => {
                if !self.allow_any_client && self.psk_digests.is_empty() && !self.local_open {
                    return AuthDecision::Reject {
                        reason: "psk auth disabled".into(),
                    };
                }
                let digest: [u8; 32] = Sha256::digest(token.as_bytes()).into();
                // Constant-time-ish comparison over digests.
                if self.psk_digests.iter().any(|d| ct_eq(d, &digest)) {
                    AuthDecision::Allow { principal: format!("psk:{}", &client_id.to_string()[..8]) }
                } else if self.local_open && self.psk_digests.is_empty() {
                    // No PSK configured and the listener is loopback-only:
                    // local single-machine deployments start without pairing.
                    AuthDecision::Allow { principal: "local".into() }
                } else {
                    AuthDecision::Reject { reason: "unknown pre-shared key".into() }
                }
            }
            AuthMethod::Certificate { fingerprint } => {
                let fp = fingerprint.to_lowercase();
                if self.enrolled_certs.iter().any(|e| e == &fp) {
                    AuthDecision::Allow { principal: format!("cert:{fp}") }
                } else {
                    AuthDecision::Reject { reason: "certificate not enrolled".into() }
                }
            }
            AuthMethod::Ntlm { user, .. } => {
                if self.allow_ntlm {
                    AuthDecision::Allow { principal: format!("ntlm:{user}") }
                } else {
                    AuthDecision::Reject {
                        reason: "ntlm disabled; use psk or certificate".into(),
                    }
                }
            }
        }
    }
}

fn ct_eq(a: &[u8; 32], b: &[u8; 32]) -> bool {
    let mut acc = 0u8;
    for (x, y) in a.iter().zip(b.iter()) {
        acc |= x ^ y;
    }
    acc == 0
}


#[cfg(test)]
mod tests {
    use super::*;

    fn psk() -> AuthMethod {
        AuthMethod::Psk { token: "anything".into() }
    }

    /// Loopback-only with no PSK is the single-machine default; a non-loopback
    /// listener must still reject the same token.
    #[test]
    fn local_open_accepts_only_when_configured() {
        let id = uuid::Uuid::new_v4();
        let closed = Authenticator::new(&[], &[], false, true);
        assert!(matches!(closed.authenticate(&psk(), &id), AuthDecision::Reject { .. }));
        let open = Authenticator::new(&[], &[], false, true).with_local_open(true);
        assert!(matches!(open.authenticate(&psk(), &id), AuthDecision::Allow { .. }));
    }

    /// A configured PSK is still enforced in local-open mode: the mode only
    /// covers "no PSK configured", it never weakens a paired broker.
    #[test]
    fn configured_psk_is_still_enforced() {
        let id = uuid::Uuid::new_v4();
        let open = Authenticator::new(&["secret".into()], &[], false, true).with_local_open(true);
        assert!(matches!(open.authenticate(&psk(), &id), AuthDecision::Reject { .. }));
        let good = AuthMethod::Psk { token: "secret".into() };
        assert!(matches!(open.authenticate(&good, &id), AuthDecision::Allow { .. }));
    }
}
