// Ol Drive - explorador de archivos de una nube (sin unidad de disco, sin Dokan).
// Todo con teclado y etiquetas claras para NVDA. La app no habla nunca por su cuenta.
#pragma once
#include "../core/config.h"
#include "../core/provider.h"
#include "../core/vfs.h"
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <wx/wx.h>

namespace oldrive {

// Dialogo para ver carpetas y archivos de una nube y trabajar con ellos:
// subir un archivo del disco, bajarlo, crear carpeta, renombrar y borrar.
class FilesDialog : public wxDialog {
public:
    FilesDialog(wxWindow* parent, const DriveConfig& cfg);

private:
    void refresh();
    void setStatus(const wxString& text);
    int selectedIndex() const;
    std::string remotePathOf(const Entry& e) const;

    void onOpen(wxCommandEvent&);
    void onUp(wxCommandEvent&);
    void onRefresh(wxCommandEvent&);
    void onUpload(wxCommandEvent&);
    void onDownload(wxCommandEvent&);
    void onMkdir(wxCommandEvent&);
    void onRename(wxCommandEvent&);
    void onDelete(wxCommandEvent&);
    void onListDoubleClick(wxCommandEvent&);
    void onListKey(wxKeyEvent&);

    DriveConfig cfg_;
    std::unique_ptr<VirtualDrive> vfs_;
    std::string cwd_;
    std::vector<Entry> entries_;

    wxStaticText* pathLabel_ = nullptr;
    wxListBox* list_ = nullptr;
    wxStaticText* status_ = nullptr;
};

// Pide un texto con etiqueta y botones en espanol (accesible con NVDA).
bool askText(wxWindow* parent, const wxString& title, const wxString& label,
             const wxString& initial, wxString& out);

}  // namespace oldrive
#endif  // _WIN32
