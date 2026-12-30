#pragma once

class ScreenAwake
{
public:
    ~ScreenAwake();
    void set(bool awake);

private:
    bool m_Awake = false;
    unsigned int m_Cookie = 0;
};
