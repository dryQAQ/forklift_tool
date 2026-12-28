#pragma once

#include <QString>
#include <QVector>
#include <QHash>

#include "forklift_perception_console/profile_model.h"
#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>

namespace forklift_perception_console {

class LocalSuiteStore {
public:
  struct Suite {
    QString id;
    uint32_t version{0};
    QString displayName;
    QString path;
    bool isTemplate{false};
    QString suiteKind;
  };

  explicit LocalSuiteStore(const QString& root = QString());
  void setRoot(const QString& root);
  QString root() const { return root_; }
  QVector<Suite> list(QString* error = nullptr) const;
  bool load(const Suite& suite,
            forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
            forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
            forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
            Profile* profile, QString* error);
  bool save(const Suite& suite, const Profile& profile,
            const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
            const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
            const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
            QString* error);
  void clearLoaded();

private:
  QString suitePath(const Suite& suite) const;
  QString root_;
  QString loadedPath_;
  QHash<QString, QByteArray> loadedDigests_;
};

}  // namespace forklift_perception_console
