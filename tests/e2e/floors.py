"""PESQ floors of the e2e suite with this plugin as the AMBE codec (urfd-ng
tests/e2e/lib/floors.py has the names and what they mean). The mbelib-neo plugin's floors:
the suite's groups pass with them with this plugin leading (2026-12-07), and xombe measures
as good as mbelib-neo or better on the suite's samples (README, Quality)."""
FLOORS = {
    "dstar_exact": 2.73,
    "dstar_tc": 2.62,
    "ysfnxdn_exact": 2.88,
    "ysfnxdn_tc": 2.48,
    "dmr_loopback_margin": 0.5,
    "dmr_echo": 2.02,
    "obp_loopback_margin": 0.5,
    "cross": 2.33,
    "ysfvw_dmr": 2.23,
    "ysfvw_dstar": 2.34,
    "ysfvw_ysfdn": 2.06,
    "dstar_dmr_tandem": 2.01,
}
