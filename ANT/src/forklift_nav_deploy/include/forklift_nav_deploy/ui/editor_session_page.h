#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_SESSION_PAGE_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_SESSION_PAGE_H

#include <optional>

#include "forklift_nav_deploy/ui/point_cloud_display_mode.h"
#include "forklift_nav_deploy/ui/render_snapshot.h"

namespace forklift_nav {

enum class SaveResult {
    Success,
    CancelledOrFailed
};

class IEditorSessionPage {
public:
    virtual ~IEditorSessionPage() = default;

    virtual bool isDirty() const = 0;
    virtual void newDocument() = 0;
    virtual void openDocument() = 0;
    virtual SaveResult save() = 0;
    virtual SaveResult saveAs() = 0;
    virtual void discardChanges() = 0;
    virtual void activate() = 0;
    virtual void deactivate() = 0;
    virtual void setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                          bool importedDataAvailable) = 0;
    virtual std::optional<RenderSnapshot> savedSnapshot() const = 0;
};

}  // namespace forklift_nav

#endif
