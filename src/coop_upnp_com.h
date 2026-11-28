// Dead Space 2 United by Richard Hafer.
#pragma once
// Windows' own UPnP NAT traversal (natupnp.h, hnetcfg.dll): asks the router to forward ports.
// The Windows SDK header is used when it is there (MSVC); otherwise the two interfaces this
// plugin calls are declared here in that header's layout (only for builds without the SDK).
#include <objbase.h>
#include <oleauto.h>

#if defined(_MSC_VER) && defined(__has_include)
#if __has_include(<natupnp.h>)
#include <natupnp.h>
#define DS2_HAVE_NATUPNP 1
#endif
#endif

#ifndef DS2_HAVE_NATUPNP
// Only released here (its own properties are never read): the layout of the dispatch interface is enough.
struct IStaticPortMapping : public IDispatch {};
struct IStaticPortMappingCollection : public IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get__NewEnum(IUnknown** enumerator) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Item(long externalPort, BSTR protocol, IStaticPortMapping** mapping) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Count(long* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE Remove(long externalPort, BSTR protocol) = 0;
    virtual HRESULT STDMETHODCALLTYPE Add(long externalPort, BSTR protocol, long internalPort, BSTR internalClient, VARIANT_BOOL enabled, BSTR description,
                                          IStaticPortMapping** mapping) = 0;
};
struct IUPnPNAT : public IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get_StaticPortMappingCollection(IStaticPortMappingCollection** collection) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DynamicPortMappingCollection(IUnknown** collection) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_NATEventManager(IUnknown** manager) = 0;
};
#endif

namespace coop_upnp_ids {
// CLSID_UPnPNAT and IID_IUPnPNAT (natupnp.h), spelled out so no uuid library is needed.
inline const CLSID kClsidUPnPNAT = {0xAE1E00AA, 0x3FD5, 0x403C, {0x8A, 0x27, 0x2B, 0xBD, 0xC3, 0x0C, 0xD0, 0xE1}};
inline const IID kIidIUPnPNAT = {0xB171C812, 0xCC76, 0x485A, {0x94, 0xD8, 0xB6, 0xB3, 0xA2, 0x79, 0x4E, 0x99}};
}  // namespace coop_upnp_ids
