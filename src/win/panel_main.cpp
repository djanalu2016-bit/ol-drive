// Ol Drive - panel de administracion (wxWidgets, pensado para NVDA).
#include "ipc_client.h"
#include "oauth_loopback.h"
#include "files_dialog.h"
#include "updater.h"
#include "version.h"
#include "../core/cloud.h"
#include "../core/provider_curl.h"
#ifdef _WIN32
#include <wx/wx.h>
#include <wx/listbox.h>
#include <wx/choicdlg.h>
#include <shellapi.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace oldrive {

static std::wstring toW(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

static const char* kTypes[] = {"ftp", "ftps", "sftp", "webdav", "gdrive", "dropbox"};
static const wchar_t* kTypeNames[] = {L"FTP", L"FTPS (FTP seguro)", L"SFTP", L"WebDAV",
                                      L"Google Drive", L"Dropbox"};
static bool isCloudType(const std::string& t) { return t == "gdrive" || t == "dropbox"; }

// ---------- dialogo agregar/editar ----------
class DriveDialog : public wxDialog {
public:
    DriveDialog(wxWindow* parent, const DriveConfig& existing, bool isNew,
                const std::vector<DriveConfig>& others)
        : wxDialog(parent, wxID_ANY, isNew ? L"Agregar nube - Ol Producciones Drive" : L"Editar nube - Ol Producciones Drive",
                   wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxTAB_TRAVERSAL),
          cfg_(existing) {
        auto* s = new wxBoxSizer(wxVERTICAL);
        auto addLabel = [&](const wxString& t) {
            s->Add(new wxStaticText(this, wxID_ANY, t), 0, wxLEFT | wxRIGHT | wxTOP, 10);
        };

        addLabel(L"Nombre de la unidad:");
        name_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(cfg_.name));
        s->Add(name_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Tipo de nube:");
        wxArrayString types;
        for (auto* t : kTypeNames) types.Add(t);
        type_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, types);
        int ti = 0;
        for (int i = 0; i < 6; i++) if (cfg_.type == kTypes[i]) ti = i;
        type_->SetSelection(ti);
        s->Add(type_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Servidor (o direccion WebDAV completa):");
        host_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(cfg_.host));
        s->Add(host_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Puerto (0 = automatico):");
        port_ = new wxTextCtrl(this, wxID_ANY, std::to_wstring(cfg_.port));
        s->Add(port_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Usuario:");
        user_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(cfg_.user));
        s->Add(user_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Clave (dejala vacia para no cambiarla):");
        pass_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD);
        s->Add(pass_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Carpeta remota (por ejemplo / o /radio):");
        path_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(cfg_.remotePath));
        s->Add(path_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        addLabel(L"Letra de la unidad en Windows:");
        wxArrayString letters;
        for (wchar_t c = L'D'; c <= L'Z'; c++) {
            bool used = false;
            for (auto& o : others)
                if (!o.letter.empty() && o.id != cfg_.id &&
                    (wchar_t)towupper((wchar_t)o.letter[0]) == c) used = true;
            if (!used) letters.Add(wxString(c) + L":");
        }
        letter_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, letters);
        wchar_t want = cfg_.letter.empty() ? L'Z' : (wchar_t)towupper((wchar_t)cfg_.letter[0]);
        int li = (int)letters.size() - 1;
        for (size_t i = 0; i < letters.size(); i++)
            if (letters[i][0] == want) { li = (int)i; break; }
        if (!letters.empty()) letter_->SetSelection(li < 0 ? 0 : li);
        s->Add(letter_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        mountOnStart_ = new wxCheckBox(this, wxID_ANY, L"Montar esta unidad al abrir Windows");
        mountOnStart_->SetValue(cfg_.enabled);
        s->Add(mountOnStart_, 0, wxLEFT | wxRIGHT | wxTOP, 10);

        // Google Drive / Dropbox: conectar cuenta
        accountText_ = new wxStaticText(this, wxID_ANY, L"");
        s->Add(accountText_, 0, wxLEFT | wxRIGHT | wxTOP, 10);
        connectBtn_ = new wxButton(this, wxID_ANY, L"Conectar cuenta con el navegador");
        s->Add(connectBtn_, 0, wxLEFT | wxRIGHT | wxTOP, 6);
        connectBtn_->Bind(wxEVT_BUTTON, &DriveDialog::onConnect, this);
        type_->Bind(wxEVT_CHOICE, &DriveDialog::onTypeChange, this);
        updateCloudUi();

        auto* btns = new wxBoxSizer(wxHORIZONTAL);
        auto* ok = new wxButton(this, wxID_OK, L"Aceptar");
        auto* cancel = new wxButton(this, wxID_CANCEL, L"Cancelar");
        btns->Add(ok, 0, wxALL, 10);
        btns->Add(cancel, 0, wxALL, 10);
        s->Add(btns, 0, wxALIGN_RIGHT);
        SetSizerAndFit(s);
        name_->SetFocus();
    }

    DriveConfig value() const {
        DriveConfig d = cfg_;
        d.name = name_->GetValue().ToUTF8().data();
        d.type = kTypes[type_->GetSelection() < 0 ? 0 : type_->GetSelection()];
        d.host = host_->GetValue().ToUTF8().data();
        d.port = wxAtoi(port_->GetValue());
        d.user = user_->GetValue().ToUTF8().data();
        wxString p = pass_->GetValue();
        if (!p.empty()) d.password = p.ToUTF8().data();
        d.remotePath = path_->GetValue().ToUTF8().data();
        if (d.remotePath.empty()) d.remotePath = "/";
        int li = letter_->GetSelection();
        if (li >= 0) {
            wxString l = letter_->GetString(li);
            d.letter = std::string(1, (char)l[0]);
        }
        d.enabled = mountOnStart_->GetValue();
        d.tls = d.type == "ftps";
        if (d.id.empty()) d.id = newId();
        return d;
    }

private:
    void updateCloudUi() {
        bool cloud = isCloudType(kTypes[type_->GetSelection() < 0 ? 0 : type_->GetSelection()]);
        connectBtn_->Show(cloud);
        accountText_->Show(cloud);
        if (cloud) {
            std::string lbl = cfg_.refreshToken.empty()
                ? "Cuenta: sin conectar"
                : "Cuenta: " + (cfg_.accountLabel.empty() ? "conectada" : cfg_.accountLabel);
            accountText_->SetLabel(wxString::FromUTF8(lbl));
        }
        // servidor/usuario/clave no aplican a nubes OAuth
        host_->Enable(!cloud); port_->Enable(!cloud);
        user_->Enable(!cloud); pass_->Enable(!cloud);
        Layout(); Fit();
    }
    void onTypeChange(wxCommandEvent&) { updateCloudUi(); }

    void onConnect(wxCommandEvent&) {
        std::string type = kTypes[type_->GetSelection() < 0 ? 0 : type_->GetSelection()];
        std::string err;
        OAuthKeys keys = loadKeys(err);
        if (!keys.loaded) {
            wxMessageBox(wxString::FromUTF8(err), L"Ol Producciones Drive", wxICON_ERROR);
            return;
        }
        auto* receiver = new LoopbackReceiver();
        if (!receiver->start(err)) {
            wxMessageBox(wxString::FromUTF8(err), L"Ol Producciones Drive", wxICON_ERROR);
            delete receiver;
            return;
        }
        std::string redirectUri = receiver->redirectUri();
        std::string verifier = pkceVerifier();
        std::string challenge = pkceChallenge(verifier);
        std::string state = pkceVerifier().substr(0, 16);
        std::string url = type == "gdrive"
            ? authUrlGoogle(keys, redirectUri, challenge, state)
            : authUrlDropbox(keys, redirectUri, challenge, state);
        ShellExecuteW(nullptr, L"open", wxString::FromUTF8(url).wc_str(), nullptr, nullptr, SW_SHOW);
        accountText_->SetLabel(L"Esperando a que conectes la cuenta en el navegador...");
        Layout();

        std::string code;
        if (!receiver->waitForCode(state, 180, code, err)) {
            wxMessageBox(wxString::FromUTF8(err), L"Ol Producciones Drive", wxICON_ERROR);
            delete receiver;
            updateCloudUi();
            return;
        }
        delete receiver;
        std::string refresh, label;
        bool ok = type == "gdrive"
            ? exchangeCodeGoogle(keys, code, redirectUri, verifier, refresh, label, err)
            : exchangeCodeDropbox(keys, code, redirectUri, verifier, refresh, label, err);
        if (!ok) {
            wxMessageBox(wxString::FromUTF8(err), L"Ol Producciones Drive", wxICON_ERROR);
            updateCloudUi();
            return;
        }
        cfg_.refreshToken = refresh;
        cfg_.accountLabel = label;
        updateCloudUi();
    }

    DriveConfig cfg_;
    wxTextCtrl *name_, *host_, *port_, *user_, *pass_, *path_;
    wxChoice *type_, *letter_;
    wxCheckBox* mountOnStart_;
    wxStaticText* accountText_;
    wxButton* connectBtn_;
};

// ---------- ventana principal ----------
enum { ID_ADD = wxID_HIGHEST + 1, ID_EDIT, ID_DEL, ID_FILES, ID_REFRESH };

class MainFrame : public wxFrame {
public:
    MainFrame() : wxFrame(nullptr, wxID_ANY, L"Ol Producciones Drive " OLDRIVE_VERSION_STR L" - Administraci\u00f3n") {
        auto* panel = new wxPanel(this);

        // Menu: sirve aunque el recorrido con Tab falle en una ventana.
        auto* mArchivo = new wxMenu();
        mArchivo->Append(ID_ADD, L"&A\u00f1adir nube...\tCtrl+N");
        mArchivo->Append(ID_EDIT, L"&Editar la nube elegida...");
        mArchivo->Append(ID_DEL, L"&Eliminar la nube elegida");
        mArchivo->AppendSeparator();
        mArchivo->Append(wxID_EXIT, L"&Salir");
        auto* mVer = new wxMenu();
        mVer->Append(ID_FILES, L"&Archivos de la nube...\tF7");
        mVer->Append(ID_REFRESH, L"Actuali&zar la lista\tF5");
        auto* mAyuda = new wxMenu();
        mAyuda->Append(wxID_ABOUT, L"&Acerca de Ol Producciones Drive");
        auto* barra = new wxMenuBar();
        barra->Append(mArchivo, L"&Archivo");
        barra->Append(mVer, L"&Ver");
        barra->Append(mAyuda, L"&Ayuda");
        SetMenuBar(barra);
        Bind(wxEVT_MENU, &MainFrame::onAdd, this, ID_ADD);
        Bind(wxEVT_MENU, &MainFrame::onEdit, this, ID_EDIT);
        Bind(wxEVT_MENU, &MainFrame::onRemove, this, ID_DEL);
        Bind(wxEVT_MENU, &MainFrame::onFiles, this, ID_FILES);
        Bind(wxEVT_MENU, &MainFrame::onReload, this, ID_REFRESH);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(true); }, wxID_EXIT);
        Bind(wxEVT_MENU, &MainFrame::onAbout, this, wxID_ABOUT);
        auto* s = new wxBoxSizer(wxVERTICAL);
        auto* caja = new wxStaticBoxSizer(wxVERTICAL, panel, L"Tus nubes");
        list_ = new wxListBox(caja->GetStaticBox(), wxID_ANY);
        list_->SetName(L"Tus nubes");
        caja->Add(list_, 1, wxEXPAND | wxALL, 6);
        s->Add(caja, 1, wxEXPAND | wxALL, 10);
        list_->Bind(wxEVT_KEY_DOWN, &MainFrame::onListKey, this);

        auto* btns = new wxBoxSizer(wxHORIZONTAL);
        auto add = [&](const wxString& label, void (MainFrame::*fn)(wxCommandEvent&)) {
            auto* b = new wxButton(panel, wxID_ANY, label);
            b->Bind(wxEVT_BUTTON, fn, this);
            btns->Add(b, 0, wxALL, 6);
            return b;
        };
        addBtn_ = add(L"&A\u00f1adir", &MainFrame::onAdd);
        add(L"&Editar", &MainFrame::onEdit);
        add(L"&Eliminar unidad", &MainFrame::onRemove);
        add(L"&Probar conexi\u00f3n", &MainFrame::onTest);
        add(L"Actuali&zar lista", &MainFrame::onReload);
        add(L"&Archivos de la nube", &MainFrame::onFiles);
        add(L"&Guardar y aplicar", &MainFrame::onSave);
        add(L"&Salir", &MainFrame::onQuit);
        s->Add(btns, 0, wxALIGN_CENTER);

        status_ = new wxStaticText(panel, wxID_ANY, L"");
        s->Add(status_, 0, wxALL, 10);
        panel->SetSizer(s);
        auto* top = new wxBoxSizer(wxVERTICAL);
        top->Add(panel, 1, wxEXPAND);
        SetSizerAndFit(top);
        SetSize(760, 520);

        // Si no hay nubes guardadas, se traen las de la app anterior (Ol Producciones Nube).
        {
            std::vector<DriveConfig> tmp;
            std::string err;
            if (!loadConfig(tmp, err) || tmp.empty()) {
                auto imp = importarDeNube(tmp);
                if (imp.importadas > 0) {
                    std::string e2;
                    saveConfig(tmp, e2);
                    importMsg_ = L"Se trajeron " + std::to_wstring(imp.importadas) +
                                 L" nubes de Ol Producciones Nube.";
                    if (imp.omitidas > 0)
                        importMsg_ += L" Otras " + std::to_wstring(imp.omitidas) +
                                      L" no se pudieron traer y hay que agregarlas a mano.";
                } else {
                    importMsg_ = L"No hab\u00eda nubes guardadas en la app anterior.";
                }
            }
        }

        reload();

        // Actualizacion automatica: se revisa sola al abrir, sin preguntar nada.
        updTimer_ = new wxTimer(this, 1002);
        Bind(wxEVT_TIMER, &MainFrame::onUpdateTick, this);
        updTimer_->Start(1500);
        std::thread([this] { comprobarActualizacion(); }).detach();
    }

    ~MainFrame() override { if (updTimer_) updTimer_->Stop(); }

private:
    void comprobarActualizacion() {
        oldrive::UpdateInfo info;
        std::string detalle;
        auto r = oldrive::BuscarActualizacion(info, &detalle);
        if (r == oldrive::Resultado::Error) {
            std::lock_guard<std::mutex> g(updMu_);
            updMsg_ = L"No se pudo revisar si hay una versi\u00f3n nueva.";
            updAviso_ = true;
            return;
        }
        if (r != oldrive::Resultado::HayNueva) return;
        {
            std::lock_guard<std::mutex> g(updMu_);
            updMsg_ = L"Hay una version nueva, la " + toW(info.name) + L". Descargando...";
        }
        updAviso_ = true;
        std::wstring ruta = oldrive::DescargarVerificado(info);
        if (ruta.empty()) return;
        {
            std::lock_guard<std::mutex> g(updMu_);
            updMsg_ = L"Instalando la version " + toW(info.name) + L". La app se cierra y se abre sola.";
        }
        updPath_ = ruta;
        updListo_ = true;
    }

    void onUpdateTick(wxTimerEvent&) {
        if (updAviso_ && !updShown_) {
            std::lock_guard<std::mutex> g(updMu_);
            if (!updMsg_.empty()) status_->SetLabel(updMsg_);
            updShown_ = true;
        }
        if (updListo_) {
            updTimer_->Stop();
            if (!oldrive::LanzarInstalador(updPath_)) {
                status_->SetLabel(L"No se pudo iniciar la actualizacion. Puedes instalarla a mano.");
                updListo_ = false;
                return;
            }
            Close(true);
        }
    }
    void reload() {
        drives_.clear();
        std::string err;
        if (!loadConfig(drives_, err) && !err.empty())
            status_->SetLabel(wxString::FromUTF8(err));

        list_->Clear();
        for (auto& d : drives_) {
            std::string tipo = d.type;
            std::string row = d.name + " - " + tipo + " - letra " + d.letter +
                (d.enabled ? "" : " (desactivada)") +
                (d.accountLabel.empty() ? "" : " - " + d.accountLabel);
            list_->Append(wxString::FromUTF8(row));
        }
        if (!drives_.empty()) {
            list_->SetSelection(0);
            list_->SetFocus();
            if (!importMsg_.empty()) status_->SetLabel(importMsg_);
        } else {
            status_->SetLabel(L"Ol Producciones Drive " OLDRIVE_VERSION_STR L". Todav\u00eda no hay nubes guardadas. Pulsa el bot\u00f3n A\u00f1adir.");
            if (addBtn_) addBtn_->SetFocus();
        }
    }
    void onAbout(wxCommandEvent&) {
        wxMessageBox(wxString(L"Ol Producciones Drive ") + OLDRIVE_VERSION_STR +
                     L".\n\nSube y baja archivos de tus nubes, y las conecta como unidades de Windows."
                     L"\n\nTodo con teclado. Los avisos salen por el lector de pantalla.",
                     L"Acerca de Ol Producciones Drive", wxOK | wxICON_INFORMATION, this);
    }

    void onListKey(wxKeyEvent& e) {
        if (e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER) {
            wxCommandEvent evt(wxEVT_BUTTON);
            onFiles(evt);
            return;
        }
        e.Skip();
    }
    int sel() {
        int i = list_->GetSelection();
        return (i >= 0 && i < (int)drives_.size()) ? i : -1;
    }

    void onAdd(wxCommandEvent&) {
        DriveConfig d;
        d.letter = "Z";
        DriveDialog dlg(this, d, true, drives_);
        if (dlg.ShowModal() == wxID_OK) {
            drives_.push_back(dlg.value());
            reloadFromMemory();
        }
    }
    void onEdit(wxCommandEvent&) {
        int i = sel();
        if (i < 0) { status_->SetLabel(L"Elige una nube de la lista primero."); return; }
        DriveDialog dlg(this, drives_[i], false, drives_);
        if (dlg.ShowModal() == wxID_OK) {
            drives_[i] = dlg.value();
            reloadFromMemory();
        }
    }
    void onRemove(wxCommandEvent&) {
        int i = sel();
        if (i < 0) { status_->SetLabel(L"Elige una nube de la lista primero."); return; }
        wxString q = L"Quitar " + wxString::FromUTF8(drives_[i].name) +
                     L"? La cuenta se olvida, pero los archivos de la nube no se borran.";
        if (wxMessageBox(q, L"Ol Producciones Drive", wxYES_NO | wxICON_QUESTION) == wxYES) {
            drives_.erase(drives_.begin() + i);
            reloadFromMemory();
        }
    }
    void onTest(wxCommandEvent&) {
        int i = sel();
        if (i < 0) { status_->SetLabel(L"Elige una nube de la lista primero."); return; }
        std::unique_ptr<Provider> prov = makeCurlProvider(drives_[i]);
        if (!prov) prov = makeCloudProvider(drives_[i]);
        std::string err;
        if (!prov) {
            status_->SetLabel(L"Esta version no maneja ese tipo de nube.");
            return;
        }
        VirtualDrive vfs(drives_[i], std::move(prov));
        bool ok;
        std::string label;
        {
            wxBusyCursor busy;
            ok = vfs.test(err);
            if (ok) label = vfs.accountLabel();
        }
        if (ok) {
            if (!label.empty()) drives_[i].accountLabel = label;
            status_->SetLabel(L"Unidad conectada: " + wxString::FromUTF8(drives_[i].accountLabel));
            reloadFromMemory();
        } else {
            status_->SetLabel(wxString::FromUTF8("Fallo la conexion: " + err));
        }
    }

    void onReload(wxCommandEvent&) {
        reload();
        status_->SetLabel(L"Lista actualizada.");
    }

    void onFiles(wxCommandEvent&) {
        int i = sel();
        if (i < 0) { status_->SetLabel(L"Elige una nube de la lista primero."); return; }
        FilesDialog dlg(this, drives_[i]);
        dlg.ShowModal();
    }
    void onSave(wxCommandEvent&) {
        std::string err;
        bool ok;
        {
            wxBusyCursor busy;
            ok = saveConfig(drives_, err);
        }
        if (ok) status_->SetLabel(L"Cambios guardados.");
        else status_->SetLabel(wxString::FromUTF8("No se pudo guardar: " + err));
    }
    void onQuit(wxCommandEvent&) { Close(true); }

    void reloadFromMemory() {
        list_->Clear();
        for (auto& d : drives_) {
            std::string row = d.name + " - " + d.type + " - letra " + d.letter +
                (d.enabled ? "" : " (desactivada)") +
                (d.accountLabel.empty() ? "" : " - " + d.accountLabel);
            list_->Append(wxString::FromUTF8(row));
        }
    }

    std::wstring importMsg_;
    std::vector<DriveConfig> drives_;
    wxListBox* list_;
    wxStaticText* status_;
    wxButton* addBtn_ = nullptr;
    wxTimer* updTimer_ = nullptr;
    std::wstring updPath_, updMsg_;
    std::mutex updMu_;
    std::atomic<bool> updAviso_{false}, updListo_{false}, updShown_{false};
};

class App : public wxApp {
public:
    bool OnInit() override {
        auto* f = new MainFrame();
        SetTopWindow(f);
        f->Show(true);
        f->Raise();
        f->SetFocus();
        return true;
    }
};

}  // namespace oldrive

wxIMPLEMENT_APP(oldrive::App);
#endif  // _WIN32
