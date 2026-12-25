//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int zeros = 0;
  for(int i = 0; i < N; i++) {
    if(array[i] == 0) {
      zeros++;
    }
  }
  //*-- specification
  // Neither out-of-bounds index contributes a zero.
  assert_exp("(= zeros (count array (- 1) (+ N 1) 0))");

  return 0;
}
