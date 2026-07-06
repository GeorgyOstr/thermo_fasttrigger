// Minimal live viewer for XIMEA cameras (MC050MG) using xiAPI.
//
// Opens the first (or given) camera and shows the live image in an OpenCV
// window with fps / exposure overlays.
//
// Usage: xi_viewer [serial]   (no serial = first detected camera)
// Keys:  + / -  exposure up/down
//        q/ESC  quit

#include <chrono>
#include <cstdio>
#include <string>

#include <m3api/xiApi.h>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>

namespace
{

bool check(XI_RETURN rc, const char* what)
{
  if (rc != XI_OK)
  {
    std::fprintf(stderr, "xiAPI error %d at %s\n", rc, what);
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv)
{
  HANDLE cam = nullptr;
  XI_RETURN rc;

  if (argc >= 2)
  {
    rc = xiOpenDeviceBy(XI_OPEN_BY_SN, argv[1], &cam);
  }
  else
  {
    rc = xiOpenDevice(0, &cam);
  }
  if (!check(rc, "xiOpenDevice")) return 1;

  char name[256] = {0};
  char serial[256] = {0};
  xiGetParamString(cam, XI_PRM_DEVICE_NAME, name, sizeof(name));
  xiGetParamString(cam, XI_PRM_DEVICE_SN, serial, sizeof(serial));
  std::printf("camera: %s  serial: %s\n", name, serial);

  int exposureUs = 10000;
  xiSetParamInt(cam, XI_PRM_IMAGE_DATA_FORMAT, XI_MONO8);
  xiSetParamInt(cam, XI_PRM_EXPOSURE, exposureUs);
  xiSetParamInt(cam, XI_PRM_BUFFER_POLICY, XI_BP_UNSAFE);

  if (!check(xiStartAcquisition(cam), "xiStartAcquisition"))
  {
    xiCloseDevice(cam);
    return 1;
  }

  const std::string window = std::string("XIMEA ") + name + " (q to quit, +/- exposure)";
  cv::namedWindow(window, cv::WINDOW_NORMAL);

  XI_IMG img;
  memset(&img, 0, sizeof(img));
  img.size = sizeof(XI_IMG);

  auto lastStat = std::chrono::steady_clock::now();
  int framesSinceStat = 0;
  double fps = 0.0;

  while (true)
  {
    if (xiGetImage(cam, 1000, &img) != XI_OK)
    {
      std::fprintf(stderr, "frame timeout\n");
      continue;
    }

    ++framesSinceStat;
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - lastStat).count();
    if (dt >= 0.5)
    {
      fps = framesSinceStat / dt;
      framesSinceStat = 0;
      lastStat = now;
    }

    cv::Mat frame(img.height, img.width, CV_8UC1, img.bp);
    cv::Mat view;
    cv::cvtColor(frame, view, cv::COLOR_GRAY2BGR);

    char text[128];
    std::snprintf(text, sizeof(text), "%dx%d  %.1f fps  exp %d us",
                  img.width, img.height, fps, exposureUs);
    cv::putText(view, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
                {0, 0, 0}, 3, cv::LINE_AA);
    cv::putText(view, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
                {255, 255, 255}, 1, cv::LINE_AA);

    cv::imshow(window, view);

    const int key = cv::waitKey(1);
    if (key == 'q' || key == 27 ||
        cv::getWindowProperty(window, cv::WND_PROP_VISIBLE) < 1)
    {
      break;
    }
    if (key == '+' || key == '=' || key == '-')
    {
      exposureUs = (key == '-') ? exposureUs * 2 / 3 : exposureUs * 3 / 2;
      if (exposureUs < 20) exposureUs = 20;
      if (exposureUs > 1000000) exposureUs = 1000000;
      xiSetParamInt(cam, XI_PRM_EXPOSURE, exposureUs);
      std::printf("exposure: %d us\n", exposureUs);
    }
  }

  xiStopAcquisition(cam);
  xiCloseDevice(cam);
  return 0;
}
