from __future__ import annotations


def resolve_device(requested: str) -> str:
    """Resolve the torch device for a requested value ("auto" picks the best)."""
    if requested != "auto":
        return requested

    import torch

    if torch.cuda.is_available():
        return "cuda"
    if getattr(torch.backends, "mps", None) and torch.backends.mps.is_available():
        return "mps"
    return "cpu"
