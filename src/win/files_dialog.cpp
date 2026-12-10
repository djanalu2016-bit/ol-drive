// Ol Drive - explorador de archivos de una nube (sin Dokan).
#include "files_dialog.h"
#include "../core/cloud.h"
#include "../core/provider_curl.h"
#ifdef _WIN32
#include <wx/wx.h>
#include <wx/filedlg.h>
#include <wx/dirdlg.h>
#include <wx/filename.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace oldrive {

// ---------- rutas remotas ----------
static std::string trimSlash(const std::string& p) {
    std::string d = p;
    while (d.size() > 1 && d.back() == '/') d.pop_back();
    return d;
}

static std::string joinPath(const std::string& dir, const std::string& name) {
    if (dir.empty() || dir == "/") return "/" + name;
    return trimSlash(dir) + "/" + name;
}

static std::string parentPath(const std::string& p) {
    std::string d = trimSlash(p);
    if (d.empty() || d == "/") return "/";
    size_t s = d.find_last_of('/');
    if (s == std::string::npos || s == 0) return "/";
    return d.substr(0, s);
}

static std::string humanSize(int64_t n) {
    if (n < 1024) return std::to_string(n) + " bytes";
    if (n < 1024 * 1024) return std::to_string(n / 1024) + " KB";
    std::ostringstream o;
    o.setf(std::ios::fixed);
    o.precision(1);
    o << (double)n / (1024.0 * 1024.0) << " MB";
    return o.str();
}

// ---------- pedir un texto ----------
bool askText(wxWindow* parent, const wxString& title, const wxString& label,
             const wxString& initial, wxString& out) {
    wxDialog dlg(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxTAB_TRAVERSAL);
    auto* s = new wxBoxSizer(wxVERTICAL);
    auto* lab = new wxStaticText(&dlg, wxID_ANY, label);
    s->Add(lab, 0, wxALL, 12);
    auto* box = new wxTextCtrl(&dlg, wxID_ANY, initial);
    s->Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);
    auto* btns = new wxBoxSizer(wxHORIZONTAL);
    btns->Add(new wxButton(&dlg, wxID_OK, L"Aceptar"), 0, wxALL, 10);
    btns->Add(new wxButton(&dlg, wxID_CANCEL, L"Cancelar"), 0, wxALL, 10);
    s->Add(btns, 0, wxALIGN_RIGHT);
    dlg.SetSizerAndFit(s);
    box->SetFocus();
    box->SelectAll();
    if (dlg.ShowModal() != wxID_OK) return false;
    out = box->GetValue();
    return true;
}

// ---------- ventana de archivos ----------
FilesDialog::FilesDialog(wxWindow* parent, const DriveConfig& cfg)
    : wxDialog(parent, wxID_ANY, L"Archivos de la nube - Ol Producciones Drive", wxDefaultPosition,
               wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxTAB_TRAVERSAL),
      cfg_(cfg) {
    cwd_ = cfg_.remotePath.empty() ? "/" : cfg_.remotePath;

    std::unique_ptr<Provider> prov = makeCurlProvider(cfg_);
    if (!prov) prov = makeCloudProvider(cfg_);
    if (prov) vfs_ = std::make_unique<VirtualDrive>(cfg_, std::move(prov));

    auto* s = new wxBoxSizer(wxVERTICAL);

    pathLabel_ = new wxStaticText(this, wxID_ANY, L"Carpeta actual: " + wxString::FromUTF8(cwd_));
    pathLabel_->SetName(L"Carpeta actual");
    s->Add(pathLabel_, 0, wxALL, 10);

    list_ = new wxListBox(this, wxID_ANY);
    list_->SetName(L"Archivos y carpetas de la nube");
    s->Add(list_, 1, wxEXPAND | wxLEFT | wxRIGHT, 10);

    auto* fila1 = new wxBoxSizer(wxHORIZONTAL);
    auto addBtn = [&](wxSizer* target, const wxString& label, void (FilesDialog::*fn)(wxCommandEvent&)) {
        auto* b = new wxButton(this, wxID_ANY, label);
        b->SetName(label);
        b->Bind(wxEVT_BUTTON, fn, this);
        target->Add(b, 0, wxALL, 6);
    };
    addBtn(fila1, L"&Abrir carpeta", &FilesDialog::onOpen);
    addBtn(fila1, L"&Subir un nivel", &FilesDialog::onUp);
    addBtn(fila1, L"&Actualizar la lista", &FilesDialog::onRefresh);
    s->Add(fila1, 0, wxALIGN_CENTER);

    auto* fila2 = new wxBoxSizer(wxHORIZONTAL);
    addBtn(fila2, L"&Subir un archivo del disco", &FilesDialog::onUpload);
    addBtn(fila2, L"&Bajar el archivo al disco", &FilesDialog::onDownload);
    s->Add(fila2, 0, wxALIGN_CENTER);

    auto* fila3 = new wxBoxSizer(wxHORIZONTAL);
    addBtn(fila3, L"Crear &carpeta", &FilesDialog::onMkdir);
    addBtn(fila3, L"&Renombrar", &FilesDialog::onRename);
    addBtn(fila3, L"&Borrar", &FilesDialog::onDelete);
    {
        auto* b = new wxButton(this, wxID_CANCEL, L"C&errar");
        b->SetName(L"Cerrar");
        fila3->Add(b, 0, wxALL, 6);
    }
    s->Add(fila3, 0, wxALIGN_CENTER);

    status_ = new wxStaticText(this, wxID_ANY, L"");
    status_->SetName(L"Estado");
    s->Add(status_, 0, wxALL, 10);

    SetSizerAndFit(s);
    SetSize(820, 560);

    list_->Bind(wxEVT_LISTBOX_DCLICK, &FilesDialog::onListDoubleClick, this);
    list_->Bind(wxEVT_KEY_DOWN, &FilesDialog::onListKey, this);

    if (!vfs_) {
        setStatus(L"No se pudo preparar esta nube. Revisa el tipo de conexion.");
    } else {
        refresh();
    }
    list_->SetFocus();
}

void FilesDialog::setStatus(const wxString& text) { status_->SetLabel(text); }

int FilesDialog::selectedIndex() const {
    int i = list_->GetSelection();
    return (i >= 0 && i < (int)entries_.size()) ? i : -1;
}

std::string FilesDialog::remotePathOf(const Entry& e) const { return joinPath(cwd_, e.name); }

void FilesDialog::refresh() {
    entries_.clear();
    list_->Clear();
    pathLabel_->SetLabel(L"Carpeta actual: " + wxString::FromUTF8(cwd_));
    if (!vfs_) return;
    std::vector<Entry> items;
    std::string err;
    {
        wxBusyCursor busy;
        if (!vfs_->list(cwd_, items, err)) {
            setStatus(wxString::FromUTF8("No se pudo leer la carpeta: " + err));
            return;
        }
    }
    // carpetas primero, y cada grupo en orden alfabetico
    std::vector<Entry> dirs, files;
    for (auto& e : items) (e.isDir ? dirs : files).push_back(e);
    auto byName = [](const Entry& a, const Entry& b) {
        return wxString::FromUTF8(a.name).CmpNoCase(wxString::FromUTF8(b.name)) < 0;
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    for (auto& e : dirs) entries_.push_back(e);
    for (auto& e : files) entries_.push_back(e);

    for (auto& e : entries_) {
        wxString row = e.isDir ? L"Carpeta: " + wxString::FromUTF8(e.name)
                               : wxString::FromUTF8(e.name) + L", " + wxString::FromUTF8(humanSize(e.size));
        list_->Append(row);
    }
    setStatus(wxString::Format(L"%d elemento(s) en esta carpeta.", (int)entries_.size()));
    if (!entries_.empty()) list_->SetSelection(0);
}

void FilesDialog::onOpen(wxCommandEvent&) {
    int i = selectedIndex();
    if (i < 0) { setStatus(L"Elige una carpeta de la lista primero."); return; }
    if (!entries_[i].isDir) { setStatus(L"Eso es un archivo. Para bajarlo usa el boton Bajar el archivo al disco."); return; }
    cwd_ = remotePathOf(entries_[i]);
    refresh();
}

void FilesDialog::onUp(wxCommandEvent&) {
    cwd_ = parentPath(cwd_);
    refresh();
}

void FilesDialog::onRefresh(wxCommandEvent&) { refresh(); }

void FilesDialog::onListDoubleClick(wxCommandEvent&) {
    int i = selectedIndex();
    if (i >= 0 && entries_[i].isDir) {
        cwd_ = remotePathOf(entries_[i]);
        refresh();
    }
}

void FilesDialog::onListKey(wxKeyEvent& ev) {
    if (ev.GetKeyCode() == WXK_BACK) {
        cwd_ = parentPath(cwd_);
        refresh();
        return;
    }
    if (ev.GetKeyCode() == WXK_F5) {
        refresh();
        return;
    }
    ev.Skip();
}

void FilesDialog::onUpload(wxCommandEvent&) {
    if (!vfs_) return;
    wxFileDialog pick(this, L"Elige el archivo que quieres subir", "", "",
                      L"Todos los archivos (*.*)|*.*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (pick.ShowModal() != wxID_OK) return;
    wxString local = pick.GetPath();
    std::ifstream in(local.ToUTF8().data(), std::ios::binary);
    if (!in) { setStatus(L"No se pudo abrir el archivo del disco."); return; }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();

    wxFileName fn(local);
    std::string remote = joinPath(cwd_, fn.GetFullName().ToUTF8().data());
    std::string err;
    bool ok;
    {
        wxBusyCursor busy;
        ok = vfs_->openWrite(remote, true, err) &&
             vfs_->writeAt(remote, 0, data, err) &&
             vfs_->closeWrite(remote, err);
        if (!ok) vfs_->abortWrite(remote);
    }
    if (ok) {
        setStatus(L"Subido: " + wxString::FromUTF8(remote) + L" (" +
                  wxString::FromUTF8(humanSize((int64_t)data.size())) + L")");
        refresh();
    } else {
        setStatus(wxString::FromUTF8("No se pudo subir: " + err));
    }
}

void FilesDialog::onDownload(wxCommandEvent&) {
    if (!vfs_) return;
    int i = selectedIndex();
    if (i < 0) { setStatus(L"Elige un archivo de la lista primero."); return; }
    if (entries_[i].isDir) { setStatus(L"Eso es una carpeta. Elige un archivo."); return; }
    const Entry entry = entries_[i];
    wxDirDialog pick(this, L"Elige la carpeta del disco donde guardarlo", "");
    if (pick.ShowModal() != wxID_OK) return;

    wxFileName dest(pick.GetPath(), wxString::FromUTF8(entry.name));
    std::ofstream out(dest.GetFullPath().ToUTF8().data(), std::ios::binary | std::ios::trunc);
    if (!out) { setStatus(L"No se pudo crear el archivo en esa carpeta."); return; }

    const size_t kChunk = 1024 * 1024;
    uint64_t offset = 0;
    std::string err;
    bool ok = true;
    {
        wxBusyCursor busy;
        for (;;) {
            std::string part;
            if (!vfs_->read(remotePathOf(entry), offset, kChunk, part, err)) { ok = false; break; }
            if (part.empty()) break;
            out.write(part.data(), (std::streamsize)part.size());
            offset += part.size();
            if (part.size() < kChunk) break;
        }
    }
    out.close();
    if (ok) {
        setStatus(L"Bajado a: " + dest.GetFullPath());
    } else {
        setStatus(wxString::FromUTF8("No se pudo bajar: " + err));
    }
}

void FilesDialog::onMkdir(wxCommandEvent&) {
    if (!vfs_) return;
    wxString name;
    if (!askText(this, L"Crear carpeta", L"Nombre de la carpeta nueva:", L"", name)) return;
    if (name.Trim().empty()) { setStatus(L"Escribe un nombre para la carpeta."); return; }
    std::string err;
    bool ok;
    {
        wxBusyCursor busy;
        ok = vfs_->mkdir(joinPath(cwd_, name.ToUTF8().data()), err);
    }
    setStatus(ok ? L"Carpeta creada: " + name : wxString::FromUTF8("No se pudo crear: " + err));
    if (ok) refresh();
}

void FilesDialog::onRename(wxCommandEvent&) {
    if (!vfs_) return;
    int i = selectedIndex();
    if (i < 0) { setStatus(L"Elige un archivo o una carpeta de la lista primero."); return; }
    const Entry entry = entries_[i];
    wxString name;
    if (!askText(this, L"Renombrar", L"Nombre nuevo:", wxString::FromUTF8(entry.name), name)) return;
    if (name.Trim().empty()) { setStatus(L"Escribe el nombre nuevo."); return; }
    std::string err;
    bool ok;
    {
        wxBusyCursor busy;
        ok = vfs_->move(remotePathOf(entry), joinPath(cwd_, name.ToUTF8().data()), err);
    }
    setStatus(ok ? L"Renombrado a: " + name : wxString::FromUTF8("No se pudo renombrar: " + err));
    if (ok) refresh();
}

void FilesDialog::onDelete(wxCommandEvent&) {
    if (!vfs_) return;
    int i = selectedIndex();
    if (i < 0) { setStatus(L"Elige un archivo o una carpeta de la lista primero."); return; }
    const Entry entry = entries_[i];
    wxString q = L"Borrar " + (entry.isDir ? wxString(L"la carpeta ") : wxString(L"el archivo ")) +
                 wxString::FromUTF8(entry.name) + L"? Esta accion no se puede deshacer.";
    if (wxMessageBox(q, L"Ol Producciones Drive", wxYES_NO | wxICON_QUESTION) != wxYES) return;
    std::string err;
    bool ok;
    {
        wxBusyCursor busy;
        ok = entry.isDir ? vfs_->rmdir(remotePathOf(entry), err) : vfs_->remove(remotePathOf(entry), err);
    }
    setStatus(ok ? L"Borrado: " + wxString::FromUTF8(entry.name)
                 : wxString::FromUTF8("No se pudo borrar: " + err));
    if (ok) refresh();
}

}  // namespace oldrive
#endif  // _WIN32
