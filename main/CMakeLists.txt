list(APPEND ADD_INCLUDE "include")
list(APPEND ADD_PRIVATE_INCLUDE "")

append_srcs_dir(ADD_SRCS "src")

list(APPEND ADD_REQUIREMENTS basic vision peripheral opencv)

register_component()

# MaixCDK release packaging defaults to MinSizeRel. Keep the latency-critical
# application code at full optimization even when dependencies use -Os.
target_compile_options(main PRIVATE -O3)
