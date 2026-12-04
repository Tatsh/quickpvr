/**
 * @file
 * Explorer preview handler for PVR textures and texture packs.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

#include <ocidl.h>
#include <propsys.h>
#include <shobjidl.h>

#include "module.h"
#include "pvr/pvr.h"

namespace QuickPvrShell {

/** Explorer preview pane for PowerVR and Sega Dreamcast PVR textures and texture packs. */
class PreviewHandler final :
    public IInitializeWithStream,
    public IObjectWithSite,
    public IOleWindow,
    public IPreviewHandler,
    public IPreviewHandlerVisuals,
    ComObject {
public:
    /** Destroy the preview window and release the site and the font. */
    ~PreviewHandler() override;

    /**
     * Get an interface of the handler. `IUnknown`, `IInitializeWithStream`, `IObjectWithSite`,
     * `IOleWindow`, `IPreviewHandler`, and `IPreviewHandlerVisuals` are supported.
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
     * Read the file to preview. A later call replaces the file.
     *
     * @param stream The file contents.
     * @param mode Access mode of the stream, unused.
     * @return `S_OK`, or the readStream() error.
     */
    IFACEMETHODIMP Initialize(IStream *stream, DWORD mode) override;

    /**
     * Set the site, and get its `IPreviewHandlerFrame` for keyboard accelerators.
     *
     * @param site The new site, or `nullptr` to release the current one.
     * @return `S_OK`.
     */
    IFACEMETHODIMP SetSite(IUnknown *site) override;

    /**
     * Get an interface of the site.
     *
     * @param iid The interface identifier.
     * @param site Receives the interface pointer, or `nullptr` on failure.
     * @return `S_OK`, `E_POINTER` for a null @p site, `E_FAIL` when no site is set, or the
     * `QueryInterface` error.
     */
    IFACEMETHODIMP GetSite(REFIID iid, void **site) override;

    /**
     * Window that hosts the preview.
     *
     * @param window Receives the parent window given to SetWindow().
     * @return `S_OK`, or `E_INVALIDARG` for a null @p window.
     */
    IFACEMETHODIMP GetWindow(HWND *window) override;

    /**
     * Context-sensitive help is not supported.
     *
     * @param enterMode Whether to enter the help mode, unused.
     * @return `E_NOTIMPL`.
     */
    IFACEMETHODIMP ContextSensitiveHelp(BOOL enterMode) override;

    /**
     * Set the window that hosts the preview and the area to draw in. A preview window that already
     * exists is moved to the new parent and resized.
     *
     * @param parent The host window.
     * @param bounds The area in client coordinates of @p parent.
     * @return `S_OK`, or `E_INVALIDARG` for a null argument.
     */
    IFACEMETHODIMP SetWindow(HWND parent, const RECT *bounds) override;

    /**
     * Change the area to draw in, and redraw.
     *
     * @param bounds The area in client coordinates of the host window.
     * @return `S_OK`, or `E_INVALIDARG` for a null @p bounds.
     */
    IFACEMETHODIMP SetRect(const RECT *bounds) override;

    /**
     * Decode the file on the first call, create the preview window when needed, and draw the
     * texture with its description below it. A texture pack becomes a contact sheet of all its
     * textures.
     *
     * @return `S_OK`, `E_FAIL` before SetWindow() or Initialize(), the decodeTexture() error, or
     * the Windows error from creating the window.
     */
    IFACEMETHODIMP DoPreview() override;

    /**
     * Destroy the preview window and discard the file and the decoded texture.
     *
     * @return `S_OK`.
     */
    IFACEMETHODIMP Unload() override;

    /**
     * The preview does not take focus.
     *
     * @return `S_FALSE`.
     */
    IFACEMETHODIMP SetFocus() override;

    /**
     * Window with the keyboard focus.
     *
     * @param window Receives the window.
     * @return `S_OK`, `E_INVALIDARG` for a null @p window, or the Windows error when no window
     * has the focus.
     */
    IFACEMETHODIMP QueryFocus(HWND *window) override;

    /**
     * Pass a keystroke to the frame of the site, for its accelerators.
     *
     * @param message The keystroke.
     * @return The frame result, or `S_FALSE` when the site has no frame.
     */
    IFACEMETHODIMP TranslateAccelerator(MSG *message) override;

    /**
     * Set the colour drawn behind the texture.
     *
     * @param color The colour.
     * @return `S_OK`.
     */
    IFACEMETHODIMP SetBackgroundColor(COLORREF color) override;

    /**
     * Set the font of the description.
     *
     * @param font The font.
     * @return `S_OK`, or `E_INVALIDARG` for a null @p font.
     */
    IFACEMETHODIMP SetFont(const LOGFONTW *font) override;

    /**
     * Set the colour of the description.
     *
     * @param color The colour.
     * @return `S_OK`.
     */
    IFACEMETHODIMP SetTextColor(COLORREF color) override;

private:
    static LRESULT CALLBACK windowProcedure(HWND window,
                                            UINT message,
                                            WPARAM wParam,
                                            LPARAM lParam);
    void paint(HDC context, const RECT &client) const;
    void releaseSite();

    std::vector<std::uint8_t> data_;
    std::optional<Pvr::Image> image_;
    std::wstring summary_;
    IUnknown *site_{};
    IPreviewHandlerFrame *frame_{};
    HWND parent_{};
    HWND window_{};
    RECT bounds_{};
    HFONT font_{};
    COLORREF backgroundColor_{GetSysColor(COLOR_WINDOW)};
    COLORREF textColor_{GetSysColor(COLOR_WINDOWTEXT)};
};

} // namespace QuickPvrShell
