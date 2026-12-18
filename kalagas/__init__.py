"""Kalagas: take an Android app apart, understand it, translate it, rebuild it, or port it."""
__version__ = "0.3.0"


class KalagasError(Exception):
    """A problem the user can act on. Printed without a traceback."""
