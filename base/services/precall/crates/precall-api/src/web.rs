/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bundled web UI served from the API
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! The bundled web UI, served from the API.
//!
//! The Docker deployment puts nginx in front of the API; a single-machine
//! install has no nginx, so the API serves the built UI itself from `--web-root`
//! and the UI's relative `/api/v1` requests stay same-origin. Only GET/HEAD are
//! served, paths are resolved inside the root (no `..`), and a path without an
//! extension falls back to `index.html` so client-side routes reload.

use axum::body::Body;
use axum::extract::Request;
use axum::http::{header, Method, StatusCode};
use axum::response::{IntoResponse, Response};
use std::path::{Path, PathBuf};

/// Map a request path to a file under `root`.
///
/// `None` when the URL traverses (`..`) or no file and no SPA fallback exist.
pub fn resolve(root: &Path, url_path: &str) -> Option<PathBuf> {
    let mut clean = PathBuf::new();
    for part in url_path.trim_start_matches('/').split('/') {
        match part {
            "" | "." => {}
            ".." => return None,
            p => clean.push(p),
        }
    }
    let candidate = root.join(&clean);
    if candidate.is_file() {
        return Some(candidate);
    }
    // Extension-less paths are client-side routes of the SPA.
    if clean.extension().is_none() {
        let index = root.join("index.html");
        if index.is_file() {
            return Some(index);
        }
    }
    None
}

pub fn content_type(path: &Path) -> &'static str {
    match path.extension().and_then(|e| e.to_str()).unwrap_or("") {
        "html" => "text/html; charset=utf-8",
        "js" => "text/javascript; charset=utf-8",
        "css" => "text/css; charset=utf-8",
        "json" => "application/json",
        "svg" => "image/svg+xml",
        "png" => "image/png",
        "jpg" | "jpeg" => "image/jpeg",
        "ico" => "image/x-icon",
        "woff2" => "font/woff2",
        "map" => "application/json",
        _ => "application/octet-stream",
    }
}

/// Axum fallback for a request that matched no API route.
pub async fn serve(root: PathBuf, req: Request) -> Response {
    if req.method() != Method::GET && req.method() != Method::HEAD {
        return StatusCode::METHOD_NOT_ALLOWED.into_response();
    }
    let Some(path) = resolve(&root, req.uri().path()) else {
        return StatusCode::NOT_FOUND.into_response();
    };
    match tokio::fs::read(&path).await {
        Ok(bytes) => {
            let body = if req.method() == Method::HEAD { Body::empty() } else { Body::from(bytes) };
            ([(header::CONTENT_TYPE, content_type(&path))], body).into_response()
        }
        Err(_) => StatusCode::NOT_FOUND.into_response(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn traversal_is_refused() {
        let root = std::env::temp_dir();
        assert!(resolve(&root, "/../../etc/passwd").is_none());
        assert!(resolve(&root, "/a/../../b").is_none());
    }

    #[test]
    fn extensionless_route_falls_back_to_index() {
        let dir = std::env::temp_dir().join(format!("precall-web-{}", uuid::Uuid::new_v4()));
        std::fs::create_dir_all(dir.join("assets")).unwrap();
        std::fs::write(dir.join("index.html"), "<html></html>").unwrap();
        std::fs::write(dir.join("assets/app.js"), "console.log(1)").unwrap();

        assert_eq!(resolve(&dir, "/"), Some(dir.join("index.html")));
        assert_eq!(resolve(&dir, "/timeline"), Some(dir.join("index.html")));
        assert_eq!(resolve(&dir, "/assets/app.js"), Some(dir.join("assets/app.js")));
        // A missing asset with an extension is 404, not the SPA shell.
        assert!(resolve(&dir, "/assets/missing.js").is_none());
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn content_types_cover_the_built_assets() {
        assert_eq!(content_type(Path::new("a/index.html")), "text/html; charset=utf-8");
        assert_eq!(content_type(Path::new("a/index-abc.js")), "text/javascript; charset=utf-8");
        assert_eq!(content_type(Path::new("a/index-abc.css")), "text/css; charset=utf-8");
        assert_eq!(content_type(Path::new("a/x.bin")), "application/octet-stream");
    }
}
