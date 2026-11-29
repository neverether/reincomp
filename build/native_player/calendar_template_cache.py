"""Build-time Jinja bytecode for the desktop Calendar's two preview pages."""
from pathlib import Path
from pickle import UnpicklingError

from jinja2 import FileSystemBytecodeCache
from jinja2.bccache import Bucket


class CalendarTemplateCache(FileSystemBytecodeCache):
    def __init__(self):
        super().__init__(str(Path(__file__).with_name("calendar-templates")))

    def get_cache_key(self, name, filename=None):
        # The installation directory can differ from the build directory.
        return super().get_cache_key(name)

    def load_bytecode(self, bucket):
        try:
            super().load_bytecode(bucket)
        except (OSError, EOFError, UnpicklingError):
            bucket.reset()

    def dump_bytecode(self, bucket):
        # Missing or edited templates compile in memory on the user's machine.
        pass


def prepare():
    from starlette.templating import Jinja2Templates

    root = Path(__file__).resolve().parent
    env = Jinja2Templates(directory=str(root / "web" / "templates")).env
    cache = CalendarTemplateCache()
    Path(cache.directory).mkdir(exist_ok=True)
    for name in ("base.html", "_info.html", "_calendar_update_choice.html",
                 "calendar_jump.html", "calendar_next.html"):
        source, _, _ = env.loader.get_source(env, name)
        bucket = Bucket(env, cache.get_cache_key(name), cache.get_source_checksum(source))
        bucket.code = env.compile(source, name=name, filename=name)
        FileSystemBytecodeCache.dump_bytecode(cache, bucket)


if __name__ == "__main__":
    prepare()
