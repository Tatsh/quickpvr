/**
 * @file
 * Explorer property handler for PVR textures.
 */
#pragma once

#include <windows.h>

#include <propsys.h>

#include "module.h"

namespace QuickPvrShell {

/**
 * Read-only Explorer properties of PowerVR and Sega Dreamcast PVR textures: dimensions, bit depth,
 * pixel format, and the number of textures in a pack.
 */
class PropertyHandler final :
    public IInitializeWithStream,
    public IPropertyStore,
    public IPropertyStoreCapabilities,
    ComObject {
public:
    /** Release the property cache. */
    ~PropertyHandler() override;

    /**
     * Get an interface of the handler. `IUnknown`, `IInitializeWithStream`, `IPropertyStore`, and
     * `IPropertyStoreCapabilities` are supported.
     *
     * @param iid The interface identifier.
     * @param object Receives the interface pointer, or `nullptr` when it is not supported.
     * @return `S_OK`, or `E_NOINTERFACE`.
     */
    IFACEMETHODIMP QueryInterface(REFIID iid, void **object) override;

    /**
     * Increment the reference count.
     *
     * @return The new count.
     */
    IFACEMETHODIMP_(ULONG) AddRef() override;

    /**
     * Decrement the reference count and delete the handler at zero.
     *
     * @return The new count.
     */
    IFACEMETHODIMP_(ULONG) Release() override;

    /**
     * Read and decode the file, and store its properties. A file that does not decode has no
     * properties. The handler can be initialised once.
     *
     * @param stream The file contents.
     * @param mode Access mode of the stream, unused.
     * @return `S_OK`, `HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED)` on a second call, the
     * readStream() error, or the error from creating or filling the property cache.
     */
    IFACEMETHODIMP Initialize(IStream *stream, DWORD mode) override;

    /**
     * Number of properties.
     *
     * @param count Receives the number, or 0 on failure.
     * @return `S_OK`, `E_POINTER` for a null @p count, or `E_UNEXPECTED` before Initialize().
     */
    IFACEMETHODIMP GetCount(DWORD *count) override;

    /**
     * Key of a property.
     *
     * @param index Index of the property, below the count from GetCount().
     * @param key Receives the key.
     * @return `S_OK`, `E_POINTER` for a null @p key, `E_UNEXPECTED` before Initialize(), or the
     * property cache error.
     */
    IFACEMETHODIMP GetAt(DWORD index, PROPERTYKEY *key) override;

    /**
     * Value of a property.
     *
     * @param key The property key.
     * @param value Receives the value, or an empty value when the property is not set.
     * @return `S_OK`, `E_POINTER` for a null @p value, `E_UNEXPECTED` before Initialize(), or the
     * property cache error.
     */
    IFACEMETHODIMP GetValue(REFPROPERTYKEY key, PROPVARIANT *value) override;

    /**
     * Reject a change. The properties are read-only.
     *
     * @param key The property key, unused.
     * @param value The new value, unused.
     * @return `STG_E_ACCESSDENIED`.
     */
    IFACEMETHODIMP SetValue(REFPROPERTYKEY key, REFPROPVARIANT value) override;

    /**
     * Reject saving. The properties are read-only.
     *
     * @return `STG_E_ACCESSDENIED`.
     */
    IFACEMETHODIMP Commit() override;

    /**
     * Whether a property can be changed. No property can.
     *
     * @param key The property key, unused.
     * @return `S_FALSE`.
     */
    IFACEMETHODIMP IsPropertyWritable(REFPROPERTYKEY key) override;

private:
    IPropertyStoreCache *cache_{};
};

} // namespace QuickPvrShell
