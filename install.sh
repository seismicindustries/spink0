#!/bin/bash
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #######
##
## seismic industries	-	changed raspap source
## 				added mode switching scripts
## 				change mode switching scripts to from cron to systemd
##

platform='unknown'
unamestr=`uname`
if [[ "$unamestr" == 'Linux' ]]; then
  if grep -qs 'Raspberry Pi' /proc/device-tree/model;
    then
      platform='linux-rpi'
    else
      platform='linux'
  fi
elif [[ "$unamestr" == 'Darwin' ]];
  then
    which -s brew
    if [[ $? != 0 ]] ;
    then
      echo -e "[ \033[1m\033[31mERROR\033[m ] Homebrew is required but it is not installed"
      exit -2
    fi
    platform='osx'
fi

if [ $platform == "unknown" ];
  then
    echo ""
    echo -e "[ \033[1m\033[31mERROR\033[m ] This install script is not compatible with the current platform."
    echo ""
   exit -1
fi

echo ""
echo ""
echo -e "\033[33m                               ("
echo -e "                             ) )"
echo -e "                            ( (  ))                "
echo -e "                             ) )("
echo -e "                              ))       ))),,        "
echo -e "       RRR                    (       /  ///       "
echo -e "                                     _ _  /"
echo -e "                             _U___  <     )  ()"
echo -e "                            / /      \_- |. //"
echo -e "                            \_|       |,-\"|//"
echo -e "                             __     ,-\"   //"
echo -e "                            /  \ ,-\"     //"
echo -e "               _  .  --. ,--\,\" \"---    //"
echo -e "           /\_/ \| \"\"  -\"    \"-.       //"
echo -e "           \  \  |                    //|"             
echo -e "          ,_\________________________//||              =^.^=    meow"
echo -e "          '--------------------------, ||" 
echo -e "             //                      \\\\||"
echo -e "            //                        \\\\|"
echo ""
echo -e "          \033[1m\033[96mSit down and relax, this will take some time...\033[m ]"
echo ""

echo ""
echo ""
echo ""
echo -e "[ \033[1m\033[96mpink\033[m ] Install dependencies --------------------------------------------------"
## WiringPi left Raspberry Pi OS; the community fork's release is pinned by its SHA-256.
WIRINGPI_DEB=wiringpi_3.20_armhf.deb
WIRINGPI_URL=https://github.com/WiringPi/WiringPi/releases/download/v3.20/$WIRINGPI_DEB
WIRINGPI_SHA256=77b66d85109374f82ed5e1da03f7e710b3ec419fd9c39db10c0d66ca1542c055

if [ $platform == "osx" ];
  then
    brew install cmake pkgconf portaudio
  else
    sudo apt-get update
    sudo apt-get install -y git cmake build-essential pkg-config portaudio19-dev libasound2-dev
    if [ $platform == "linux-rpi" ];
      then
        wget -q $WIRINGPI_URL -O /tmp/$WIRINGPI_DEB
        echo "$WIRINGPI_SHA256  /tmp/$WIRINGPI_DEB" | sha256sum --check --quiet || exit -3
        sudo apt-get install -y /tmp/$WIRINGPI_DEB
    fi
fi

echo ""
echo ""
echo ""
echo -e "[ \033[1m\033[96mpink\033[m ] Update submodules -----------------------------------------------------"
git submodule update --init --recursive

echo ""
echo ""
echo ""
if [ "$1" == "no-ui" ];
  then
    echo -e "[ \033[1m\033[96mpink\033[m ] Build and install nanomsg for the WebSocket UI ----------------------"
    cd modules/nanomsg
    mkdir build
    cd build
    cmake ..
    make
    sudo make install
    sudo ldconfig
    cd ../../../
fi


echo ""
echo ""
echo ""
echo -e "[ \033[1m\033[96mpink\033[m ] Build pink, run the tests, install the binary and the service ---"

## The C++17 build needs more than the Pi Zero's 512 MB; swap lives only as long as the build.
BUILD_SWAP=/var/tmp/spink0-build.swap
if [ $platform == "linux-rpi" ] && [ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -lt 1000000 ];
  then
    sudo fallocate -l 1G $BUILD_SWAP && sudo chmod 600 $BUILD_SWAP && sudo mkswap -q $BUILD_SWAP && sudo swapon $BUILD_SWAP
    trap 'sudo swapoff $BUILD_SWAP; sudo rm -f $BUILD_SWAP' EXIT
fi

rm -rf build
if [ "$1" == "no-ui" ]
  then
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PI_ZERO=OFF -DUSE_WEBSOCKET=ON -DJUST_INSTALL_CEREAL=ON
  else
    echo -e "[ \033[1m\033[96mpink\033[m ] Raspberry Pi Zero shield support is enabled ---------------------------"
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PI_ZERO=ON -DUSE_WEBSOCKET=OFF
fi
cmake --build build || exit -4
ctest --test-dir build --output-on-failure || exit -5

if [ $platform == "linux-rpi" ];
  then
    ## An install from before pinkd.service left an init script, which would start a second pinkd.
    if [ -e /etc/init.d/pink ]; then
        sudo /etc/init.d/pink stop || true
        sudo update-rc.d -f pink remove
        sudo rm -f /etc/init.d/pink
    fi
    sudo cmake --install build
    sudo systemctl daemon-reload
    sudo systemctl enable pinkd.service
    sudo systemctl restart pinkd.service
fi

echo ""
echo ""
echo ""
if [ $platform == "linux-rpi" ];
  then
    echo -e "[ \033[1m\033[96mpink\033[m ] Installation completed; pinkd is running (systemctl status pinkd)."
  else
    echo -e "[ \033[1m\033[96mpink\033[m ] Build completed"
fi
echo ""
echo ""
echo ""
