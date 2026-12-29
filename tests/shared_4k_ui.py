"""Exercise the shared desktop at 4K, including a late Retina layout."""
from shared_adaptation_ui import exercise


if __name__ == "__main__":
    for scenario in ("coalesced4k", "flight4k", "fixed4k", "wheel4k",
                     "retina4k", "relay4k", "slow4k", "manual4k"):
        exercise(scenario)
