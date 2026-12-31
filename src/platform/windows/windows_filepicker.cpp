#include "windows_filepicker.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <combaseapi.h>
#include <shobjidl.h>

#include <QDir>
#include <QUrl>
#include <string>
#include <vector>

namespace {

class ComScope {
public:
    ComScope() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        m_shouldUninit = SUCCEEDED(hr);
    }
    ~ComScope() {
        if (m_shouldUninit)
            CoUninitialize();
    }
    ComScope(const ComScope &) = delete;
    ComScope &operator=(const ComScope &) = delete;

private:
    bool m_shouldUninit = false;
};

template <typename T>
class ComPtrGuard {
public:
    ~ComPtrGuard() {
        if (ptr)
            ptr->Release();
    }
    T *ptr = nullptr;
};

} // namespace

WindowsFilePicker::WindowsFilePicker(QObject *parent) : FilePicker(parent) {}

void WindowsFilePicker::showDialog(const FileDialogRequest &request) {
    ComScope com;

    const bool isOpen = (request.mode == FileDialogRequest::Mode::Open);
    ComPtrGuard<IFileDialog> dialog;
    const HRESULT createHr = CoCreateInstance(
        isOpen ? CLSID_FileOpenDialog : CLSID_FileSaveDialog,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dialog.ptr));
    if (FAILED(createHr) || !dialog.ptr) {
        emit failed(tr("Could not open the Windows file dialog."));
        return;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog.ptr->GetOptions(&options))) {
        options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
        if (isOpen)
            options |= FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST;
        else
            options |= FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST;
        dialog.ptr->SetOptions(options);
    }

    if (!request.title.isEmpty()) {
        const std::wstring title = request.title.toStdWString();
        dialog.ptr->SetTitle(title.c_str());
    }
    if (!request.acceptLabel.isEmpty()) {
        const std::wstring label = request.acceptLabel.toStdWString();
        dialog.ptr->SetOkButtonLabel(label.c_str());
    }
    if (!isOpen && !request.suggestedName.isEmpty()) {
        const std::wstring name = request.suggestedName.toStdWString();
        dialog.ptr->SetFileName(name.c_str());
    }
    if (!request.initialFolder.isEmpty()) {
        ComPtrGuard<IShellItem> folderItem;
        const std::wstring nativeDir = QDir::toNativeSeparators(request.initialFolder).toStdWString();
        if (SUCCEEDED(SHCreateItemFromParsingName(nativeDir.c_str(), nullptr, IID_PPV_ARGS(&folderItem.ptr)))
            && folderItem.ptr) {
            dialog.ptr->SetFolder(folderItem.ptr);
        }
    }

    std::vector<std::wstring> filterNames;
    std::vector<std::wstring> filterSpecs;
    std::vector<COMDLG_FILTERSPEC> comSpecs;
    filterNames.reserve(static_cast<size_t>(request.filters.size()));
    filterSpecs.reserve(static_cast<size_t>(request.filters.size()));
    comSpecs.reserve(static_cast<size_t>(request.filters.size()));
    for (const FileFilter &filter : request.filters) {
        if (filter.patterns.isEmpty())
            continue;
        filterNames.push_back(filter.name.toStdWString());
        filterSpecs.push_back(filter.patterns.join(QLatin1Char(';')).toStdWString());
        comSpecs.push_back({filterNames.back().c_str(), filterSpecs.back().c_str()});
    }
    if (!comSpecs.empty()) {
        dialog.ptr->SetFileTypes(static_cast<UINT>(comSpecs.size()), comSpecs.data());
        dialog.ptr->SetFileTypeIndex(1);
    }

    const HRESULT showHr = dialog.ptr->Show(nullptr);
    if (showHr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return;
    if (FAILED(showHr)) {
        emit failed(tr("The Windows file dialog failed."));
        return;
    }

    ComPtrGuard<IShellItem> resultItem;
    if (FAILED(dialog.ptr->GetResult(&resultItem.ptr)) || !resultItem.ptr) {
        emit failed(tr("The Windows file dialog failed."));
        return;
    }

    PWSTR filePath = nullptr;
    if (FAILED(resultItem.ptr->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) || !filePath) {
        emit failed(tr("The Windows file dialog failed."));
        return;
    }
    const QString localPath = QString::fromWCharArray(filePath);
    CoTaskMemFree(filePath);

    const QUrl url = QUrl::fromLocalFile(localPath);
    if (!url.isValid() || url.isEmpty())
        return;
    if (isOpen)
        emit importSelected(url, request.format);
    else
        emit exportSelected(url, request.format);
}
