"""Optional ADE host inspection adapter; AuthorityGate remains outside this module."""
def inspect_candidate(dispatcher,request,*,source_epoch,source_sha,scope_sha):
    receipt=dispatcher.dispatch(request,source_epoch=source_epoch,source_sha=source_sha,scope_sha=scope_sha)
    # Under no circumstance does a proof status authorize an effect. The host must
    # re-check current inputs and use its separate AuthorityGate.
    return {"verification_status":receipt["status"],"verification_receipt":receipt,
            "action_authorized":False,"requires_authority_gate":True,
            "requires_atomic_freshness_recheck":True}
