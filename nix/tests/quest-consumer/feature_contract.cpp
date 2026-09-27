#include <quest.h>

#if QUEST_COMPILE_MPI != EXPECT_MPI
#error "Installed QuEST MPI capability does not match EXPECT_MPI"
#endif
#if QUEST_COMPILE_SUBCOMM != EXPECT_SUBCOMM
#error "Installed QuEST subcommunicator capability does not match EXPECT_SUBCOMM"
#endif
#if QUEST_COMPILE_CUDA != EXPECT_CUDA
#error "Installed QuEST CUDA capability does not match EXPECT_CUDA"
#endif
#if QUEST_COMPILE_CUQUANTUM != EXPECT_CUQUANTUM
#error "Installed QuEST cuQuantum capability does not match EXPECT_CUQUANTUM"
#endif

int main() { return 0; }
