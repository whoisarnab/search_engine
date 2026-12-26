#pragma once

#include "minisearch/search.hpp"

namespace httplib {
class Server;
}

namespace minisearch {

class ApiServer {
public:
    ApiServer(const SQLiteStorage& storage, const SearchEngine& search_engine);

    void register_routes(httplib::Server& server) const;

private:
    const SQLiteStorage& storage_;
    const SearchEngine& search_engine_;
};

} // namespace minisearch
