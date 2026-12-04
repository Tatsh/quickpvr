/**
 * @file
 * Class factory that creates the COM objects of the shell extension.
 */
#pragma once

#include <windows.h>

#include <unknwn.h>

#include "module.h"

namespace QuickPvrShell {

/** Creates one kind of COM object for `DllGetClassObject`. */
class ClassFactory final : public IClassFactory, ComObject {
public:
    /** Function creating a new object with a reference count of one. */
    using Creator = IUnknown *(*)();

    /**
     * Create a factory.
     *
     * @param creator Function creating the objects.
     */
    explicit ClassFactory(Creator creator);

    /**
     * Get an interface of the factory. Only `IUnknown` and `IClassFactory` are supported.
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
     * Decrement the reference count and delete the factory at zero.
     *
     * @return The new count.
     */
    IFACEMETHODIMP_(ULONG) Release() override;

    /**
     * Create an object with the creator function and get an interface of it.
     *
     * @param outer Controlling object for aggregation. It must be `nullptr`.
     * @param iid The interface identifier.
     * @param object Receives the interface pointer.
     * @return `S_OK`, `E_POINTER` for a null @p object, `CLASS_E_NOAGGREGATION` for a non-null
     * @p outer, `E_OUTOFMEMORY` when the object cannot be created, or the `QueryInterface` error.
     */
    IFACEMETHODIMP CreateInstance(IUnknown *outer, REFIID iid, void **object) override;

    /**
     * Prevent or allow unloading of the DLL.
     *
     * @param lock `TRUE` to take a count with addModuleReference(), `FALSE` to release one.
     * @return `S_OK`.
     */
    IFACEMETHODIMP LockServer(BOOL lock) override;

private:
    Creator creator_;
};

} // namespace QuickPvrShell
