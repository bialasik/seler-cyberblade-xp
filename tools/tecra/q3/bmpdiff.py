"""bmpdiff.py KATALOG_A KATALOG_B N [N ...]: liczba różnych pikseli (i największa różnica
składowej) między glbN.bmp w dwóch katalogach. Uruchamiać z python3 -I."""
import sys


def pixels(path):
    with open(path, 'rb') as f:
        return f.read()[54:]


def main():
    a, b, nums = sys.argv[1], sys.argv[2], sys.argv[3:]
    out = []
    for n in nums:
        x = pixels('%s/glb%s.bmp' % (a, n))
        y = pixels('%s/glb%s.bmp' % (b, n))
        diff = [max(abs(x[k + j] - y[k + j]) for j in range(3))
                for k in range(0, min(len(x), len(y)) - 2, 3) if x[k:k + 3] != y[k:k + 3]]
        out.append('%s:%d%s' % (n, len(diff), '(max %d)' % max(diff) if diff else ''))
    print(b.rstrip('/').split('/')[-1], 'różnice:', ' '.join(out))


if __name__ == '__main__':
    main()
