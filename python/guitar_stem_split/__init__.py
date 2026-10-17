from .config import AppConfig, RuntimeOptions

__all__ = ["AppConfig", "RuntimeOptions", "run_pipeline"]


def __getattr__(name: str):
    # run_pipeline pulls the torch stack; keep it lazy so lightweight commands
    # (workspace-state, expand-url, search-urls, import-url) start fast.
    if name == "run_pipeline":
        from .pipeline import run_pipeline

        return run_pipeline
    raise AttributeError(f"module {__name__!r} has no attribute {name!r}")
