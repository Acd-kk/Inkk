# List source files explicitly so a newly added file cannot enter the build by accident.
target_include_directories(inkk_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(inkk_core PRIVATE
    app/actions.cpp
    app/drawer.cpp
    app/fileactions.cpp
    app/fileopenevents.cpp
    app/fileopenevents.h
    app/insert.cpp
    app/language.cpp
    app/language.h
    app/links.cpp
    app/mainwindow.cpp
    app/mainwindow.h
    app/navigation.cpp
    app/outline.cpp
    app/preferences.cpp
    app/publishdialog.cpp
    app/shortcutsettings.cpp
    app/shortcutsettings.h
    app/typographysettings.cpp
    app/typographysettings.h
    app/upload.cpp
    app/windowevents.cpp
    app/windowui.cpp
    app/workspacefiles.cpp

    assistant/assistantconfig.cpp
    assistant/assistantpanel.cpp
    assistant/assistantpanel.h
    assistant/chat.cpp
    assistant/chat.h
    assistant/inlineassistant.cpp
    assistant/revision.cpp

    documents/archive.cpp
    documents/archive.h
    documents/documentio.cpp
    documents/documentio.h
    documents/guides.h
    documents/linediff.cpp
    documents/linediff.h
    documents/package.cpp
    documents/package.h
    documents/session.cpp
    documents/session.h

    editor/linkpopup.cpp
    editor/linkpopup.h
    editor/markdowneditor.cpp
    editor/markdowneditor.h
    editor/paperlayout.cpp
    editor/paperlayout.h
    editor/tableeditor.cpp
    editor/tablehandles.cpp

    export/export.cpp
    export/export.h
    export/office_math.cpp
    export/pdfoutline.cpp
    export/pdfoutline.h
    export/webpage.cpp
    export/word.cpp

    integrations/desktop.cpp
    integrations/desktop.h
    integrations/explorer.cpp
    integrations/imagehost.cpp
    integrations/imagehost.h
    integrations/traymenu.cpp
    integrations/traymenu.h
    integrations/vault.cpp
    integrations/vault.h

    markdown/markdowncommands.cpp
    markdown/markdowncommands.h
    markdown/markup.cpp
    markdown/markup.h
    markdown/tableops.cpp
    markdown/tableops.h

    preview/filepreview.cpp
    preview/filepreview.h
    preview/markdownpreview.cpp
    preview/markdownpreview.h
    preview/officepreview.cpp
    preview/pdfpreview.cpp

    render/charts.cpp
    render/charts.h
    render/documentlayout.cpp
    render/pagemetrics.h
    render/publication.cpp
    render/publication.h
    render/syntax.cpp
    render/textstyle.cpp
    render/textstyle.h
    render/typeset.cpp
    render/typeset.h

    ui/appearance.cpp
    ui/appearance.h
    ui/dialog.cpp
    ui/dialog.h
    ui/formcontrols.cpp
    ui/formcontrols.h
    ui/fontpicker.cpp
    ui/fontpicker.h
    ui/menustyle.cpp
    ui/resultdelegate.cpp
    ui/resultdelegate.h
    ui/searchbar.cpp
    ui/searchbar.h
    ui/shortcuts.h
    ui/theme.cpp
    ui/theme.h
    ui/workspacetree.cpp
    ui/workspacetree.h

    workspace/graph.cpp
    workspace/graph.h
    workspace/notelinks.cpp
    workspace/notelinks.h
    workspace/workspaceindex.cpp
    workspace/workspaceindex.h
)
