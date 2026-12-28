// wmi.cpp - Windows Management Instrumentation, which answers one question.
//
// The question is Microsoft's own. "XInput and DirectInput" tells a game how
// to keep a pad from reporting twice: in its DirectInput enumeration callback
// it opens WMI's ROOT\CIMV2, asks Win32_PNPEntity for its instances and reads
// each one's DeviceID for the VID and PID a joystick's instance GUID names; an
// ID carrying "IG_" is an XInput pad, which the game then leaves to XInput.
//
// If the same attached pad is served through both APIs, expose a single
// PnP row matching its DirectInput product so the guest can use XInput.
#include "dinput_joystick.h"
#include <cstdio>
#include "com.h"
#include "dx.h"
#include "../runtime/imports.h"
#include "../runtime/memory.h"

#include <stddef.h>
#include <string.h>
#include <iterator>

namespace {

#define GUID_BYTES(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7)                                        \
    {(uint8_t)((a) & 0xff),                                                                        \
     (uint8_t)(((a) >> 8) & 0xff),                                                                 \
     (uint8_t)(((a) >> 16) & 0xff),                                                                \
     (uint8_t)(((a) >> 24) & 0xff),                                                                \
     (uint8_t)((b) & 0xff),                                                                        \
     (uint8_t)(((b) >> 8) & 0xff),                                                                 \
     (uint8_t)((c) & 0xff),                                                                        \
     (uint8_t)(((c) >> 8) & 0xff),                                                                 \
     d0,                                                                                           \
     d1,                                                                                           \
     d2,                                                                                           \
     d3,                                                                                           \
     d4,                                                                                           \
     d5,                                                                                           \
     d6,                                                                                           \
     d7}

const uint8_t CLSID_WbemLocator_[16] =
    GUID_BYTES(0x4590f811, 0x1d3a, 0x11d0, 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24);
const uint8_t IID_IWbemLocator_[16] =
    GUID_BYTES(0xdc12a687, 0x737f, 0x11cf, 0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24);
const uint8_t IID_IWbemServices_[16] =
    GUID_BYTES(0x9556dc99, 0x828c, 0x11cf, 0xa3, 0x7e, 0x00, 0xaa, 0x00, 0x32, 0x40, 0xc7);
const uint8_t IID_IEnumWbemClassObject_[16] =
    GUID_BYTES(0x027947e1, 0xd731, 0x11ce, 0xa3, 0x57, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01);

const uint32_t WBEM_S_FALSE = 0x00000001u; // the enumerator's end: S_FALSE in WMI's own terms

ComObj *locator_create() {
    return com_new(K_WBEM);
}

// A fresh object seen through `iface`, for `out`. The status is what the call
// returns: E_OUTOFMEMORY when the object could not be made, E_POINTER when
// the guest gave nowhere to put it, and S_OK with the view written otherwise.
uint32_t hand_out(ComIface iface, uint32_t out) {
    ComObj *o = com_new(K_WBEM);
    const uint32_t view = o ? com_view(o, iface) : 0;
    if (!view) {
        if (o)
            com_release(o);
        return E_OUTOFMEMORY;
    }
    if (!out || !gm_valid(out, 4)) {
        com_release(o);
        return E_POINTER;
    }
    wr32(out, view);
    return S_OK;
}

// ConnectServer(this, NetworkResource, User, Password, Locale, SecurityFlags,
// Authority, Context, ppNamespace): services over whatever namespace was
// named.
void WbemLocator_ConnectServer(X86 *c) {
    const uint32_t out = arg(c, 8);
    if (out && gm_valid(out, 4))
        wr32(out, 0);
    if (!com_this_arg(c, IF_WBEM_LOCATOR)) {
        com_ret(c, E_FAIL);
        return;
    }
    com_ret(c, hand_out(IF_WBEM_SERVICES, out));
}

// CreateInstanceEnum(this, Class, Flags, Context, ppEnum) and ExecQuery(this,
// QueryLanguage, Query, Flags, Context, ppEnum) both return enumerators.
// Only a direct request for Win32_PNPEntity can yield the shared pad.
void hand_out_enumeration(X86 *c, int out_index) {
    const uint32_t out = arg(c, out_index);
    if (out && gm_valid(out, 4))
        wr32(out, 0);
    if (!com_this_arg(c, IF_WBEM_SERVICES)) {
        com_ret(c, E_FAIL);
        return;
    }
    uint32_t hr = hand_out(IF_WBEM_ENUMERATOR, out);
    if (hr == S_OK && out_index == 4 && arg(c, 1) && gm_wstr(arg(c, 1), 64) == "Win32_PNPEntity" &&
        joy_served() && (host_pad_native_apis() & 2) && host_pad_attached()) {
        com_this(rd32(out))->wbem_pad = true;
    }
    com_ret(c, hr);
}

void WbemServices_CreateInstanceEnum(X86 *c) {
    hand_out_enumeration(c, 4);
}

void WbemServices_ExecQuery(X86 *c) {
    hand_out_enumeration(c, 5);
}

// One virtual device. A short batch still returns its row with WBEM_S_FALSE.
void WbemEnumerator_Next(X86 *c) {
    auto *o = com_this_arg(c, IF_WBEM_ENUMERATOR);
    uint32_t count = arg(c, 2), objects = arg(c, 3), returned = arg(c, 4);
    if (!o || !returned || !gm_valid(returned, 4))
        return com_ret(c, E_POINTER);
    wr32(returned, 0);
    if (!count)
        return com_ret(c, S_OK);
    if (!o->wbem_pad || o->wbem_consumed)
        return com_ret(c, WBEM_S_FALSE);
    uint32_t hr = hand_out(IF_WBEM_OBJECT, objects);
    if (hr != S_OK)
        return com_ret(c, hr);
    o->wbem_consumed = true;
    wr32(returned, 1);
    com_ret(c, count == 1 ? S_OK : WBEM_S_FALSE);
}

void WbemEnumerator_Reset(X86 *c) {
    auto *o = com_this_arg(c, IF_WBEM_ENUMERATOR);
    if (o)
        o->wbem_consumed = false;
    com_ret(c, o ? S_OK : E_FAIL);
}

void WbemEnumerator_Skip(X86 *c) {
    auto *o = com_this_arg(c, IF_WBEM_ENUMERATOR);
    if (!o)
        return com_ret(c, E_FAIL);
    uint32_t count = arg(c, 2);
    bool available = o->wbem_pad && !o->wbem_consumed;
    if (count)
        o->wbem_consumed = true;
    com_ret(c, count <= uint32_t(available) ? S_OK : WBEM_S_FALSE);
}

void WbemEnumerator_Clone(X86 *c) {
    auto *o = com_this_arg(c, IF_WBEM_ENUMERATOR);
    if (!o)
        return com_ret(c, E_FAIL);
    uint32_t out = arg(c, 1);
    uint32_t hr = hand_out(IF_WBEM_ENUMERATOR, out);
    if (hr == S_OK) {
        auto *copy = com_this(rd32(out));
        copy->wbem_pad = o->wbem_pad;
        copy->wbem_consumed = o->wbem_consumed;
    }
    com_ret(c, hr);
}

// IWbemClassObject::Get(DeviceID) returns a VARIANT owning a BSTR.
void WbemObject_Get(X86 *c) {
    uint32_t out = arg(c, 3), type = arg(c, 4), flavor = arg(c, 5);
    if (!com_this_arg(c, IF_WBEM_OBJECT) || !arg(c, 1) || gm_wstr(arg(c, 1), 64) != "DeviceID")
        return com_ret(c, 0x80041002u);
    if (!out || !gm_valid(out, 16) || (type && !gm_valid(type, 4)) ||
        (flavor && !gm_valid(flavor, 4)))
        return com_ret(c, E_POINTER);
    const auto *g = GUID_RecompPadProduct_;
    char id[64];
    unsigned len =
        snprintf(id, sizeof id, "USB\\VID_%02X%02X&PID_%02X%02X&IG_00\\0", g[1], g[0], g[3], g[2]);
    uint32_t b = heap_alloc(6 + 2 * len, true);
    if (!b)
        return com_ret(c, E_OUTOFMEMORY);
    wr32(b, 2 * len);
    di_put_wide(b + 4, id, len + 1);
    gm_zero(out, 16);
    wr16(out, 8);
    wr32(out + 8, b + 4);
    if (type)
        wr32(type, 8);
    if (flavor)
        wr32(flavor, 0);
    com_ret(c, S_OK);
}

const ComMethod g_wbem_object[] = {
    {"QueryInterface", 3, com_QueryInterface},
    {"AddRef", 1, com_AddRef},
    {"Release", 1, com_Release},
    {"GetQualifierSet", 2, com_stub_notimpl},
    {"Get", 6, WbemObject_Get},
};

const ComMethod g_wbem_locator[] = {
    {"QueryInterface", 3, com_QueryInterface},
    {"AddRef", 1, com_AddRef},
    {"Release", 1, com_Release},
    {"ConnectServer", 9, WbemLocator_ConnectServer},
};

const ComMethod g_wbem_services[] = {
    {"QueryInterface", 3, com_QueryInterface},
    {"AddRef", 1, com_AddRef},
    {"Release", 1, com_Release},
    {"OpenNamespace", 6, com_stub_notimpl},
    {"CancelAsyncCall", 2, com_stub_notimpl},
    {"QueryObjectSink", 3, com_stub_notimpl},
    {"GetObject", 6, com_stub_notimpl},
    {"GetObjectAsync", 5, com_stub_notimpl},
    {"PutClass", 5, com_stub_notimpl},
    {"PutClassAsync", 5, com_stub_notimpl},
    {"DeleteClass", 5, com_stub_notimpl},
    {"DeleteClassAsync", 5, com_stub_notimpl},
    {"CreateClassEnum", 5, com_stub_notimpl},
    {"CreateClassEnumAsync", 5, com_stub_notimpl},
    {"PutInstance", 5, com_stub_notimpl},
    {"PutInstanceAsync", 5, com_stub_notimpl},
    {"DeleteInstance", 5, com_stub_notimpl},
    {"DeleteInstanceAsync", 5, com_stub_notimpl},
    {"CreateInstanceEnum", 5, WbemServices_CreateInstanceEnum},
    {"CreateInstanceEnumAsync", 5, com_stub_notimpl},
    {"ExecQuery", 6, WbemServices_ExecQuery},
    {"ExecQueryAsync", 6, com_stub_notimpl},
    {"ExecNotificationQuery", 6, com_stub_notimpl},
    {"ExecNotificationQueryAsync", 6, com_stub_notimpl},
    {"ExecMethod", 8, com_stub_notimpl},
    {"ExecMethodAsync", 7, com_stub_notimpl},
};

const ComMethod g_wbem_enumerator[] = {
    {"QueryInterface", 3, com_QueryInterface},
    {"AddRef", 1, com_AddRef},
    {"Release", 1, com_Release},
    {"Reset", 1, WbemEnumerator_Reset},
    {"Next", 5, WbemEnumerator_Next},
    {"NextAsync", 3, com_stub_notimpl},
    {"Skip", 3, WbemEnumerator_Skip},
    {"Clone", 2, WbemEnumerator_Clone},
};

// CoSetProxyBlanket(pProxy, AuthnLevel, ImpLevel, AuthInfo, AuthnSvc, AuthzSvc,
// Capabilities, ServerPrincName): every proxy here is an object in the guest's
// own memory, so whatever blanket the game lays over it is accepted.
void o_CoSetProxyBlanket(X86 *c) {
    set_eax(c, arg(c, 0) ? S_OK : E_INVALIDARG);
}

} // namespace

void wmi_register() {
    com_define(IF_WBEM_LOCATOR, "fastprox.dll", "IWbemLocator", g_wbem_locator,
               std::size(g_wbem_locator));
    com_define(IF_WBEM_SERVICES, "fastprox.dll", "IWbemServices", g_wbem_services,
               std::size(g_wbem_services));
    com_define(IF_WBEM_ENUMERATOR, "fastprox.dll", "IEnumWbemClassObject", g_wbem_enumerator,
               std::size(g_wbem_enumerator));

    com_define(IF_WBEM_OBJECT, "fastprox.dll", "IWbemClassObject", g_wbem_object,
               std::size(g_wbem_object));
    com_bind(IF_WBEM_OBJECT, K_WBEM);
    com_bind(IF_WBEM_LOCATOR, K_WBEM);
    com_bind(IF_WBEM_SERVICES, K_WBEM);
    com_bind(IF_WBEM_ENUMERATOR, K_WBEM);

    com_register_iid(IF_WBEM_LOCATOR, IID_IWbemLocator_);
    com_register_iid(IF_WBEM_SERVICES, IID_IWbemServices_);
    com_register_iid(IF_WBEM_ENUMERATOR, IID_IEnumWbemClassObject_);

    com_register_class(CLSID_WbemLocator_, "WbemLocator", IF_WBEM_LOCATOR, locator_create);

    static const ImportShim shims[] = {
        {"ole32.dll", "CoSetProxyBlanket", 8, o_CoSetProxyBlanket},
    };
    imports_register(shims, std::size(shims));
}
