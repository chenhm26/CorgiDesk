"""Check independent preference and account profiles across viewer restarts."""
from contextlib import closing
import tempfile

from history_ui import accounts, preferences
from loopback import listener


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as settings:
        preferences(settings)
    with tempfile.TemporaryDirectory() as settings, closing(listener()) as one, closing(listener()) as two:
        accounts(settings, one, two)
