//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int source[N];
  int prefix[N];
  //*-- computation
  int total = 0;
  for(int i = 0; i < N; i++) {
    prefix[i] = total;
    total = total + source[i];
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k N)) "
             "(= ([] prefix k) (sum source 0 k))))");

  return 0;
}
