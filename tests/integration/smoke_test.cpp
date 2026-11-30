#include <gtest/gtest.h>

#include "mdfeed/book.hpp"
#include "mdfeed/feed_file.hpp"
#include "mdfeed/net.hpp"
#include "mdfeed/protocol.hpp"

TEST(Skeleton, SharedHeadersCompile) { EXPECT_EQ(mdfeed::packet_header_size, 20U); }
