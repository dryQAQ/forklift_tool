#ifndef FORKLIFT_NAV_DEPLOY_JSON_MAP_WORKSPACE_H
#define FORKLIFT_NAV_DEPLOY_JSON_MAP_WORKSPACE_H

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUndoStack>
#include <QVector>

#include "forklift_nav_deploy/json/json_map_document.h"
#include "forklift_nav_deploy/json/json_types.h"

namespace forklift_nav {
namespace jsonv2 {

class UpdateDocumentRecordsCommand;

class JsonMapValidator {
public:
    static QVector<Diagnostic> validate(const JsonBundle& bundle);
};

class JsonMapWorkspace : public QObject {
    Q_OBJECT

public:
    static constexpr int kDefaultUndoLimit = 100;

    explicit JsonMapWorkspace(QObject* parent = nullptr);

    static QStringList fileNames();
    static JsonBundle emptyBundle();
    static JsonMapDocument emptyDocument();

    const JsonMapDocument& document() const { return document_; }
    const JsonMapDocument& savedDocument() const { return savedDocument_; }
    JsonBundle bundle() const;
    JsonBundle savedBundle() const;
    const QVector<Diagnostic>& diagnostics() const { return diagnostics_; }
    const QString& currentDirectory() const { return currentDirectory_; }
    QVector<QUuid> bindingRowIds() const;
    QUndoStack* undoStack() { return &undoStack_; }

    bool isDirty() const;
    bool hasErrors() const;
    bool hasDocument() const { return hasDocument_; }
    bool hasSavedDocument() const { return hasSavedDocument_; }

    void newDocument();
    bool loadDirectory(const QString& directory, QString* errorMessage = nullptr);
    bool save(QString* errorMessage = nullptr);
    bool saveAs(const QString& directory, QString* errorMessage = nullptr);
    void replaceDocument(const JsonMapDocument& document, const QString& commandText,
                         const QString& mergeKey = QString());
    void replaceNodeTransforms(const JsonMapDocument& document,
                               const QStringList& nodeIds,
                               const QString& commandText,
                               const QString& mergeKey = QString());
    void replaceEdge(int edgeIndex, const JsonEdge& edge,
                     const QString& commandText,
                     const QString& mergeKey = QString());
    void applyDocument(const JsonMapDocument& document);
    // Keep the six-file JSON boundary available to import/export and tests;
    // Documents are decoded into typed schema_v2 structures immediately.
    void replaceBundle(const JsonBundle& bundle, const QString& commandText,
                       const QString& mergeKey = QString());
    void applyBundle(const JsonBundle& bundle);
    void discardChanges();

    void validate();

signals:
    void changed();
    void diagnosticsChanged();
    void saved(const QString& directory);
    void recovered(const QStringList& notes);

private:
    static void ensureBindingRowIds(JsonBundle* bundle, const JsonBundle* previous = nullptr);
    friend class ReplaceDocumentCommand;
    friend class UpdateDocumentRecordsCommand;

    bool readBundle(const QString& directory, JsonBundle* output, QString* errorMessage) const;
    static QVector<QByteArray> readRawFiles(const QString& directory);
    bool writeDocument(const QString& directory, JsonMapDocument document,
                       bool skipIfUnchanged, QString* errorMessage);
    void updateDerivedMeta(JsonMapDocument* document) const;
    static void normalizeDocument(JsonMapDocument* document);
    void applyRecordChanges(const QVector<int>& nodeIndices,
                            const QVector<JsonNode>& nodes,
                            const QVector<int>& edgeIndices,
                            const QVector<JsonEdge>& edges);
    void invalidateBundleCache();

    JsonMapDocument document_;
    JsonMapDocument savedDocument_;
    QString currentDirectory_;
    // Raw bytes last seen on disk, in fileNames() order. Used to prove an
    // "unchanged" save really has nothing to write.
    QVector<QByteArray> diskSnapshot_;
    QVector<Diagnostic> diagnostics_;
    QUndoStack undoStack_;
    mutable JsonBundle cachedBundle_;
    mutable bool bundleCacheValid_ = false;
    bool hasDocument_ = false;
    bool hasSavedDocument_ = false;
};

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
