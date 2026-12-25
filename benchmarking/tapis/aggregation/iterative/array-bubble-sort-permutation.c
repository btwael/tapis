//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int source[N];
  int target[N];
  //*-- computation
  for(int i = 0; i < N; i++) {
    target[i] = source[i];
  }
  for(int end = N; end > 1; end--) {
    for(int j = 1; j < end; j++) {
      if(target[j - 1] > target[j]) {
        int tmp = target[j - 1];
        target[j - 1] = target[j];
        target[j] = tmp;
      }
    }
  }
  //*-- specification
  for(int k = 1; k < N; k++) {
    assert(target[k - 1] <= target[k]);
  }
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k N)) "
             "(= (count target 0 N ([] source k)) (count source 0 N ([] source k)))))");

  return 0;
}
