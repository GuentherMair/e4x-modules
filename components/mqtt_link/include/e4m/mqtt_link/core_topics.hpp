#pragma once

#include <initializer_list>
#include <string_view>

#include "e4m/mqtt_link/topic.hpp"

namespace e4m::mqtt_link {

using Topic = FixedText<kMaxTopic>;

// The topics every device has; a product derives its table from this one.
struct CoreTopics {
  struct Entry {
    Topic* topic;
    std::string_view suffix;
  };

  FixedText<kMaxBase> base;
  Topic availability;
  Topic sys_state;
  Topic sys_set;
  Topic debug_log;
  Topic debug_trace;  // debug/<product::kTraceName>

 protected:
  // Fills the own topics and those of `product`; on error all are empty.
  TopicError build_all(std::string_view base_template,
                       std::string_view hostname,
                       std::initializer_list<Entry> product);
};

}  // namespace e4m::mqtt_link
