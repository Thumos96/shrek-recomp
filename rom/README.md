# rom/

Put **your own** disc image of *Shrek* (North America / USA, title ID `544D0001`)
here as `rom/game.iso`. Any other name ending in `.iso` also works, as long as
it is the only one. Both plain XISO images and full disc images are read.

The build checks that the disc's `default.xbe` is the one this project was made
from (SHA-1 `a185cae73715eecc9dae737ced77cc21a294cbbf`), and stops if it is not.

Everything in this directory except this README is ignored by git. Never commit
or share game images. Then double-click `build-desktop.cmd` in the folder above
(Windows), or run `sh build-desktop.sh` (Linux).
