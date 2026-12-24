//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  bool has_duplicate = false;
  unsigned int i = 0;
  while(i < N) {
    unsigned int j = i + 1;
    while(j < N) {
      if(array[i] == array[j]) {
        has_duplicate = true;
      }
      j++;
    }
    i++;
  }
  //*-- specification
  assert_exp(
      "(=> has_duplicate (exists ((k Int) (l Int)) (and (<= 0 k) (< k l) (< l N) (= ([] array k) ([] array l)))))");

  return 0;
}
