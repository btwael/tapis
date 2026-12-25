//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  for(int i = 0; i < N; i++) {
    if(array[i] != 0) {
      array[i] = 1;
    }
  }
  //*-- specification
  assert_exp("(= (sum array 0 N) (count array 0 N 1))");

  return 0;
}
