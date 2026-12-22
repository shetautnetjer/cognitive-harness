#include "reopen.hpp"
#include "adi/read_evidence.hpp"
#include "adi/work_plan.hpp"
#include "cog03_weights.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace adi::harness {
namespace {
using Features = std::array<int,10>;

double infer(const Features& x) {
    using namespace cog03;
    double hidden[12]{};
    for (int i=0;i<10;++i) {
        const double z=scale[i] ? (x[i]-center[i])/scale[i] : 0;
        for (int j=0;j<12;++j) hidden[j]+=z*w1[12*i+j];
    }
    double y=0;
    for (int j=0;j<12;++j) y+=std::max(0.0,hidden[j]+b1[j])*w2[j];
    return output[0]+output[1]*(y+b2[0]);
}

bool bounded(const JsonValue& value, int hi) {
    const auto n=value.as_int();
    return n && *n>=0 && *n<=hi;
}

bool features(const JsonValue& c, const JsonObject& now, const ReadAudit& audit, Features& x) {
    const auto* stats=c.get("stats");
    if (!stats || !stats->as_array() || stats->as_array()->size()!=10) return false;
    for (const auto& pair : *stats->as_array()) {
        const auto* p=pair.as_array();
        if (!p || p->size()!=2 || !bounded((*p)[0],8) || !bounded((*p)[1],800)) return false;
    }
    const auto& reads=*c.get("reads")->as_object();
    for (const auto& kv:reads) if (!bounded(kv.second,9)) return false;
    x[0]=static_cast<int>(reads.size());
    for (const auto& k:audit.different) {
        // All keys were checked against the fixed ten-field schema by audit_reads.
        const int a=static_cast<int>(*reads.at(k).as_int());
        const int b=static_cast<int>(*now.at(k).as_int());
        const auto& pair=*stats->as_array()->at(k[0]-'0').as_array();
        const int hits=static_cast<int>(*pair[0].as_int());
        x[1]++;
        x[2]+=std::abs(a-b);
        x[3]=std::max(x[3],std::abs(a-b));
        x[4]+=(a>=5)!=(b>=5);
        x[5]+=std::min(a,b)==0;
        x[6]=std::max(x[6],hits);
        x[7]=std::max(x[7],static_cast<int>(*pair[1].as_int()));
        x[8]+=b-a;
        x[9]+=hits;
    }
    x[8]=std::abs(x[8]);
    return true;
}
JsonValue invalid() { return JsonObject{{"status","invalid"}}; }
}  // namespace

JsonValue reopen(const JsonValue& input) {
    const auto* values=input.get("values");
    const auto* rows=input.get("crystals");
    const auto basis=input.get_string("basis");
    const auto ranker=input.get("ranker") ? input.get_string("ranker") : "sensitivity";
    if (ranker!="sensitivity" && ranker!="boros") return invalid();
    if (basis.empty() || !values || !values->as_array() || values->as_array()->size()!=10 ||
        !rows || !rows->as_array() || rows->as_array()->empty() || rows->as_array()->size()>256)
        return invalid();
    JsonObject now;
    int index=0;
    for (const auto& v:*values->as_array()) {
        if (!bounded(v,9)) return invalid();
        now.emplace(std::to_string(index++),v);
    }
    JsonObject details;
    JsonArray jobs;
    for (const auto& c:*rows->as_array()) {
        const auto id=c.get_string("id");
        if (id.empty() || details.count(id)) return invalid();
        auto audit=audit_reads(c,now,basis);
        Features x{};
        JsonObject item;
        double score=1;
        if (audit.comparable && features(c,now,audit,x)) {
            const double raw=infer(x);
            if (!std::isfinite(raw)) return invalid();
            JsonArray vector;
            for (int n:x) vector.emplace_back(n);
            item={{"features",vector},{"raw",raw},{"recommend",raw>=0.5},
                  {"reason",audit.reopen()?"read_changed":"stable"}};
            // Both policies share the same required set. The deterministic
            // order compares hit count first, then accumulated effect.
            score=ranker=="boros" ? std::clamp(raw,0.0,1.0) : (801*x[6]+x[7])/7208.0;
        } else {
            audit.comparable=false;
            item={{"reason","unverified"}};
        }
        item["required"]=audit.reopen();
        details[id]=std::move(item);
        if (audit.reopen())
            jobs.emplace_back(JsonObject{{"id",id},{"needs",JsonArray{}},{"cost",1},{"score",score}});
    }
    JsonValue wave=JsonObject{{"status","complete"},{"selected",JsonArray{}}};
    if (!jobs.empty()) {
        wave=plan_work(JsonObject{{"goal","refresh crystals"},{"revision",basis},
               {"budget",static_cast<int>(jobs.size())},{"workers",2},{"jobs",jobs}});
        if (wave.get_string("status")!="dispatch") return invalid();
    }
    return JsonObject{{"status",jobs.empty()?"stable":"reopen"},{"records",details},
                      {"ranker",ranker},{"selected",*wave.get("selected")},{"model",cog03::model_id}};
}
}  // namespace adi::harness
