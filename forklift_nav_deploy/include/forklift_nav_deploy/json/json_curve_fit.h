#ifndef FORKLIFT_NAV_DEPLOY_JSON_CURVE_FIT_H
#define FORKLIFT_NAV_DEPLOY_JSON_CURVE_FIT_H

#include <QPointF>
#include <QStringList>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace forklift_nav {
namespace jsonv2 {

QStringList orderCurveNodesForFitting(const JsonMapDocument& document,
                                      const QStringList& nodeIds);

bool fitCurveControls(const JsonMapDocument& document, const QStringList& orderedNodeIds,
                      QPointF* control1, QPointF* control2);

bool inheritCurveEdgeProperties(const JsonMapDocument& document,
                                const QStringList& orderedNodeIds,
                                JsonEdge* curveEdge);

void defaultCurveControls(const QPointF& start, const QPointF& end,
                          QPointF* control1, QPointF* control2);

bool collapseNodeSequenceToCurve(JsonMapDocument* document,
                                 const QStringList& orderedNodeIds,
                                 int curveEdgeIndex, int* collapsedEdgeIndex = nullptr);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
