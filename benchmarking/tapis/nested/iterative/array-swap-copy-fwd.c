//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int source[N];
  int target[N];
  //*-- computation
  unsigned int i = 0;
  while(i < N - 1) {
    target[i] = source[i + 1];
    target[i + 1] = source[i];
    i = i + 2;
  }
  if(i < N) {
    target[i] = source[i];
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k N)) "
             "(exists ((j Int)) (and (<= 0 j) (< j N) (= ([] source k) ([] target j))))))");

  return 0;
}
