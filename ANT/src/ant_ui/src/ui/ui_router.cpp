#include "ant_ui/ui/ui_router.h"

#include <utility>

namespace ant_ui
{
namespace ui
{

void UiRouter::registerSink(protocol::Module module, Sink sink)
{
  sinks_.insert(static_cast<int>(module), std::move(sink));
}

void UiRouter::setFallback(Sink sink)
{
  fallback_ = std::move(sink);
}

void UiRouter::dispatch(const QVector<protocol::UiFrame>& frames)
{
  QHash<int, QVector<protocol::UiFrame>> grouped;
  grouped.reserve(sinks_.size());
  for (const protocol::UiFrame& frame : frames)
  {
    grouped[static_cast<int>(frame.module)].append(frame);
  }

  for (auto it = grouped.begin(); it != grouped.end(); ++it)
  {
    const auto sink = sinks_.constFind(it.key());
    if (sink != sinks_.constEnd() && *sink)
    {
      (*sink)(it.value());
      continue;
    }
    if (fallback_)
    {
      fallback_(it.value());
      continue;
    }
    dropped_.fetch_add(static_cast<quint64>(it.value().size()));
  }
}

}  // namespace ui
}  // namespace ant_ui
