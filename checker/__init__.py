"""IT Hackathon 2026 Exact Vector Checker & SVG Exporter package."""

from checker.exact_checker import (
    EPS,
    KERF_GAP,
    check_solution,
)
from checker.svg_export import export_svg

__all__ = [
    "EPS",
    "KERF_GAP",
    "check_solution",
    "export_svg",
]
