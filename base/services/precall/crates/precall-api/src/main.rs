/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     precall-api HTTP server binary
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! `precall-api` — HTTP server binary.

use clap::Parser;
use precall_api::{build_router, build_router_with_web, ApiState, Embedder};
use precall_store::objects::load_or_create_key;
use std::net::SocketAddr;
use std::path::PathBuf;
use std::sync::Arc;

#[derive(Parser, Clone)]
#[command(name = "precall-api", about = "Precall query API (Recall-compatible REST + WS)")]
struct Cli {
    /// Listen address, e.g. 127.0.0.1:8080
    #[arg(long, env = "PRECALL_API_LISTEN", default_value = "127.0.0.1:8080")]
    listen: SocketAddr,

    /// Data root shared with the broker (contains {client}/ukg.db etc.)
    #[arg(long, env = "PRECALL_DATA_ROOT")]
    data_root: PathBuf,

    /// Bearer token(s) for the API. Repeatable. Empty = loopback-open.
    #[arg(long = "token", env = "PRECALL_API_TOKEN", value_delimiter = ',')]
    tokens: Vec<String>,

    /// AI pipeline base URL; empty/absent = built-in local embedder.
    #[arg(long, env = "PRECALL_AI_URL")]
    ai_url: Option<String>,

    /// Embedding dimension for the si_* stores.
    #[arg(long, env = "PRECALL_EMBEDDING_DIM", default_value_t = 384)]
    embedding_dim: usize,

    /// Disable the background embedding/enrichment worker.
    #[arg(long, env = "PRECALL_DISABLE_ENRICHER")]
    no_enricher: bool,

    /// Directory of the built web UI. Served at / when set; absent = API only.
    #[arg(long, env = "PRECALL_WEB_ROOT")]
    web_root: Option<PathBuf>,

    /// Internal: invoked by the Service Control Manager.
    #[arg(long, hide = true)]
    as_service: bool,
}

async fn run_api(cli: Cli) -> anyhow::Result<()> {
    let embedder = match cli.ai_url {
        Some(url) if !url.is_empty() => Embedder::Http {
            base: url.trim_end_matches('/').to_string(),
            client: reqwest::Client::new(),
        },
        _ => Embedder::Local,
    };
    let embedder = Arc::new(embedder);

    let object_key = load_or_create_key(&cli.data_root)?;

    let state = ApiState {
        data_root: cli.data_root.clone(),
        embedder: embedder.clone(),
        object_key,
        auth: precall_api::auth::ApiAuth::new(&cli.tokens),
        embedding_dim: cli.embedding_dim,
    };
    state.auth.note_open_mode();

    if !cli.no_enricher {
        precall_api::enrich::spawn_enricher(
            cli.data_root.clone(),
            embedder,
            cli.embedding_dim,
            std::time::Duration::from_secs(5),
            object_key,
        );
    }

    let app = build_router_with_web(build_router(state), cli.web_root.clone());
    let listener = tokio::net::TcpListener::bind(cli.listen).await?;
    tracing::info!("precall-api listening on {}", cli.listen);
    axum::serve(listener, app).await?;
    Ok(())
}

fn main() -> anyhow::Result<()> {
    tracing_subscriber::fmt::init();
    let cli = Cli::parse();
    if cli.as_service {
        #[cfg(windows)]
        {
            let service_cli = cli.clone();
            return precall_service::run("PrecallApi", move || {
                let rt = tokio::runtime::Builder::new_multi_thread()
                    .enable_all()
                    .build()
                    .expect("precall-api runtime");
                if let Err(e) = rt.block_on(run_api(service_cli)) {
                    tracing::error!("precall-api: {e}");
                }
            })
            .map_err(Into::into);
        }
        #[cfg(not(windows))]
        {
            anyhow::bail!("--as-service is only available on Windows");
        }
    }
    let rt = tokio::runtime::Builder::new_multi_thread().enable_all().build()?;
    rt.block_on(run_api(cli))
}
