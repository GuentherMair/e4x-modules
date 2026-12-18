#include "e4m/mqtt_link/core_topics.hpp"

#include "e4m/product.hpp"

namespace e4m::mqtt_link {

TopicError CoreTopics::build_all(std::string_view base_template,
                                 std::string_view hostname,
                                 std::initializer_list<Entry> product) {
  const Entry own[] = {
      {&availability, "availability"}, {&sys_state, "sys/state"},
      {&sys_set, "sys/set"},           {&debug_log, "debug/log"},
      {&debug_trace, "debug/"},
  };
  const auto clear = [&] {
    base.clear();
    for (const Entry& e : own) e.topic->clear();
    for (const Entry& e : product) e.topic->clear();
  };
  clear();
  const TopicError e = expand_base(base_template, hostname, base);
  if (e != TopicError::None) return e;
  bool ok = true;
  for (const Entry& en : own) {
    ok = ok && join_topic(base.view(), en.suffix, *en.topic);
  }
  ok = ok && debug_trace.append(product::kTraceName);
  for (const Entry& en : product) {
    ok = ok && join_topic(base.view(), en.suffix, *en.topic);
  }
  if (ok) return TopicError::None;
  clear();
  return TopicError::TooLong;
}

}  // namespace e4m::mqtt_link
