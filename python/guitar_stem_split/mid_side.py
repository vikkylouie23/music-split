from __future__ import annotations

import torch


def encode_mid_side(stereo: torch.Tensor) -> tuple[torch.Tensor, torch.Tensor]:
    left, right = stereo[0], stereo[1]
    mid = 0.5 * (left + right)
    side = 0.5 * (left - right)
    return mid, side


def stereo_width(stereo: torch.Tensor) -> float:
    mid, side = encode_mid_side(stereo)
    mid_energy = float(mid.pow(2).mean().sqrt().item()) + 1e-8
    side_energy = float(side.pow(2).mean().sqrt().item())
    return side_energy / mid_energy

