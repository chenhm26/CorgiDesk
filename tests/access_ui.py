"""Query the same client object a Windows MSAA reader receives on focus."""
import ctypes as c
from ctypes import wintypes as w
from uuid import UUID


class Variant(c.Structure):
    # x64 VARIANT. The 16-byte payload also accommodates VT_RECORD.
    _fields_ = [("vt", w.WORD), ("reserved", w.WORD * 3), ("value", c.c_long), ("tail", c.c_byte * 12)]


def accessible(window):
    ole = c.OleDLL("ole32")
    ole.CoInitialize(None)
    try:
        iid = (c.c_ubyte * 16).from_buffer_copy(UUID("618736e0-3c3d-11cf-810c-00aa00389b71").bytes_le)
        obj = c.c_void_p()
        c.OleDLL("oleacc").AccessibleObjectFromWindow(w.HWND(window), -4, iid, c.byref(obj))
        table = c.cast(obj, c.POINTER(c.POINTER(c.c_void_p))).contents
        try:
            def get(slot, result):
                method = c.WINFUNCTYPE(w.LONG, c.c_void_p, Variant, c.c_void_p)(table[slot])
                assert method(obj, Variant(vt=3), c.byref(result)) >= 0

            name = c.c_void_p()
            get(10, name)  # IAccessible::get_accName
            try:
                label = c.wstring_at(name) if name.value else ""
            finally:
                c.WinDLL("oleaut32").SysFreeString(name)
            role, state = Variant(), Variant()
            get(13, role)
            get(14, state)
            assert role.vt == state.vt == 3  # VT_I4
            return label, role.value, state.value
        finally:
            c.WINFUNCTYPE(w.ULONG, c.c_void_p)(table[2])(obj)
    finally:
        ole.CoUninitialize()
