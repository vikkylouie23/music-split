from __future__ import annotations

import warnings


warnings.filterwarnings(
    "ignore",
    message=r".*load_with_torchcodec.*",
    category=UserWarning,
    module=r"torchaudio\._backend\.utils",
)


from .cli import main

if __name__ == "__main__":
    raise SystemExit(main())
