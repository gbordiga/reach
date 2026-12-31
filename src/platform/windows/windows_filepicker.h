#pragma once

#include "filepicker.h"

class WindowsFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit WindowsFilePicker(QObject *parent = nullptr);

    void showDialog(const FileDialogRequest &request) override;
};
