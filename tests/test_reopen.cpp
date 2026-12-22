#include "../src/reopen.hpp"
#include <stdexcept>

using namespace adi;
using adi::harness::reopen;

int main() {
    JsonArray stats(10,JsonArray{0,0});
    auto crystal=[&](const char* id,int sensitivity) {
        stats[2]=JsonArray{sensitivity,16};
        return JsonObject{{"id",id},{"basis","p"},{"complete",true},{"stats",stats},
                          {"reads",JsonObject{{"2",3}}}};
    };
    auto a=crystal("a",1), b=crystal("b",4), c=crystal("c",8);
    JsonArray values(10,0);
    JsonObject request{{"basis","p"},{"values",values},{"crystals",JsonArray{a,b,c}}};
    auto check=[](bool condition){ if (!condition) throw std::runtime_error("bad reopen decision"); };
    const auto plan=reopen(request);
    check(plan.get_string("status")=="reopen");
    check(plan.get("selected")->dump()==R"(["c","b"])");
    request["ranker"]="boros";
    const auto ml=reopen(request);
    check(*ml.get("records")==*plan.get("records"));
    check(ml.get("selected")->as_array()->size()==2);
    values[2]=3;
    request["values"]=values;
    check(reopen(request).get_string("status")=="stable");
    a["complete"]=false;
    request["crystals"]=JsonArray{a,b,c};
    check(reopen(request).get("selected")->dump()==R"(["a"])");
    request["crystals"]=JsonArray{a,a};
    check(reopen(request).get_string("status")=="invalid");
    request["crystals"]=JsonArray{b};
    request["ranker"]=false;
    check(reopen(request).get_string("status")=="invalid");
    request.erase("ranker");
    request["basis"]="other";
    check(reopen(request).get("selected")->dump()==R"(["b"])");
    request["values"]=JsonArray{1};
    check(reopen(request).get_string("status")=="invalid");
}
