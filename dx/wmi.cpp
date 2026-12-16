// wmi.cpp - Windows Management Instrumentation, which answers one question.
//
// The question is Microsoft's own. "XInput and DirectInput" tells a game how
// to keep a pad from reporting twice: in its DirectInput enumeration callback
// it opens WMI's ROOT\CIMV2, asks Win32_PNPEntity for its instances and reads
// each one's DeviceID for the VID and PID a joystick's instance GUID names; an
// ID carrying "IG_" is an XInput pad, which the game then leaves to XInput.
//
// The enumerator answers with no rows. This host has no PnP entities to
// describe, which says the kit's own pad is not one of the game's XInput
// devices: the answer a pad the game is meant to read through DirectInput
// gets. Nothing is returned then, so the rows are never asked for.
//
// Object model: K_WBEM is all three objects, one view each. The vtable slot
// orders and argument counts follow wbemcli.h.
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
// named. There is nothing in any of them.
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
// QueryLanguage, Query, Flags, Context, ppEnum): a class has no instances
// here and a query matches nothing, and both end in the same enumeration,
// handed out through their last argument.
void hand_out_enumeration(X86 *c, int out_index) {
    const uint32_t out = arg(c, out_index);
    if (out && gm_valid(out, 4))
        wr32(out, 0);
    if (!com_this_arg(c, IF_WBEM_SERVICES)) {
        com_ret(c, E_FAIL);
        return;
    }
    com_ret(c, hand_out(IF_WBEM_ENUMERATOR, out));
}

void WbemServices_CreateInstanceEnum(X86 *c) {
    hand_out_enumeration(c, 4);
}

void WbemServices_ExecQuery(X86 *c) {
    hand_out_enumeration(c, 5);
}

// Next(this, Timeout, Count, Objects, Returned): no rows were ever selected,
// so none is fetched and the status is the end of the enumeration.
void WbemEnumerator_Next(X86 *c) {
    const uint32_t returned = arg(c, 4);
    if (!com_this_arg(c, IF_WBEM_ENUMERATOR)) {
        com_ret(c, E_FAIL);
        return;
    }
    if (returned && gm_valid(returned, 4))
        wr32(returned, 0);
    com_ret(c, WBEM_S_FALSE);
}

void WbemEnumerator_Reset(X86 *c) {
    if (com_this_arg(c, IF_WBEM_ENUMERATOR))
        com_ret(c, S_OK);
    else
        com_ret(c, E_FAIL);
}

void WbemEnumerator_Skip(X86 *c) {
    if (com_this_arg(c, IF_WBEM_ENUMERATOR))
        com_ret(c, WBEM_S_FALSE); // nothing to skip over
    else
        com_ret(c, E_FAIL);
}

// Clone(this, ppEnum): the same enumeration, which here is another empty one.
void WbemEnumerator_Clone(X86 *c) {
    const uint32_t out = arg(c, 1);
    if (out && gm_valid(out, 4))
        wr32(out, 0);
    if (!com_this_arg(c, IF_WBEM_ENUMERATOR)) {
        com_ret(c, E_FAIL);
        return;
    }
    com_ret(c, hand_out(IF_WBEM_ENUMERATOR, out));
}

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
