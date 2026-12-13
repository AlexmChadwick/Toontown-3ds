#pragma once

namespace tt::build {

// "TT3DS-BUILD <VERSION> <git commit>[-dirty]". Packaging looks for this exact string in the
// executable (tools/release/build_one_scan_cia.sh, verify_content.py --build).
extern const char kBuildId[];

} // namespace tt::build
